#pragma once

#include <algorithm>
#include <climits>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <zlib.h>

#include "file_reader.hpp"
#include "name_hash.hpp"
#include "package_header.hpp"
#include "resource_entry.hpp"
#include "resource_kind.hpp"

namespace upak
{
    // Пакет .obp: заголовок, список ресурсов и сжатые данные.
    //
    // После заголовка (46 байт):
    //   referenceCount × u64   назначение не установлено (с хешами имён пакетов из manifest.bin не совпадают)
    //   resourceCount × u64    хеши имён ресурсов (resourceNameHash)
    //   ...                    до tableOffset — данные, назначение которых не установлено
    // На tableOffset (tableLength байт):
    //   resourceCount × (u32 size, u32 metadataLength, metadata)
    //   resourceCount × u32    blockOffset (см. ResourceEntry)
    // На dataOffset — блоки: u32 размер после распаковки, затем zlib-поток.
    //   blockLayout 0: блок один, в нём данные всех ресурсов подряд в порядке таблицы;
    //   blockLayout 1: блок на ресурс, блок ресурса i начинается на blockOffset[i].
    //
    // Пакет не владеет байтами: они лежат в отображённом в память media.upak.
    // Распаковка ленивая: при одном блоке — весь пакет при первом запросе,
    // при блоке на ресурс — только запрошенный ресурс.
    class Package
    {
    public:
        // bytes — от начала пакета; могут идти дальше его конца (до конца архива)
        explicit Package(std::span<const unsigned char> bytes)
            : bytes_{bytes}, header_{readHeader(bytes)}
        {
            FileReader r{bytes_};
            r.seek(PackageHeader::kSize);

            references_.reserve(header_.referenceCount);
            for (std::uint32_t i = 0; i < header_.referenceCount; ++i)
                references_.push_back(r.read_le<std::uint64_t>());

            resources_.resize(header_.resourceCount);
            for (std::uint32_t i = 0; i < header_.resourceCount; ++i)
            {
                resources_[i].index = i;
                resources_[i].hash = r.read_le<std::uint64_t>();
            }
            if (r.tell() > header_.tableOffset)
                throw std::runtime_error("OBPK: хеши ресурсов залезают на таблицу размеров");

            r.seek(header_.tableOffset);
            std::size_t offset = 0;
            for (auto &res : resources_)
            {
                res.size = r.read_le<std::uint32_t>();
                const auto metaLength = r.read_le<std::uint32_t>();
                const auto meta = r.next(metaLength);
                res.metadata.assign(meta.begin(), meta.end());
                res.offset = offset;
                offset += res.size;
            }
            decodedSize_ = offset;
            for (auto &res : resources_)
                res.blockOffset = r.read_le<std::uint32_t>();
            if (r.tell() != std::size_t{header_.tableOffset} + header_.tableLength)
                throw std::runtime_error("OBPK: таблица размеров не совпадает с tableLength");
            if (header_.dataOffset > bytes_.size())
                throw std::runtime_error("OBPK: dataOffset за пределами пакета");

            for (const auto &res : resources_)
                byHash_.emplace(res.hash, res.index);
        }

        [[nodiscard]] const PackageHeader &header() const noexcept { return header_; }
        [[nodiscard]] const std::vector<std::uint64_t> &references() const noexcept { return references_; }
        [[nodiscard]] const std::vector<ResourceEntry> &resources() const noexcept { return resources_; }
        [[nodiscard]] std::size_t decodedSize() const noexcept { return decodedSize_; }

        // все ресурсы с таким именем (у одного имени бывает BOD, меш и LOC)
        [[nodiscard]] std::vector<const ResourceEntry *> find(std::string_view name) const
        {
            return find(resourceNameHash(name));
        }

        [[nodiscard]] std::vector<const ResourceEntry *> find(std::uint64_t hash) const
        {
            std::vector<const ResourceEntry *> out;
            const auto [first, last] = byHash_.equal_range(hash);
            for (auto it = first; it != last; ++it)
                out.push_back(&resources_[it->second]);
            std::ranges::sort(out, {}, &ResourceEntry::index);
            return out;
        }

        // Распакованные данные ресурса. Распаковывается при первом запросе и
        // остаётся в кэше пакета. Объект не потокобезопасен: кэш меняется.
        [[nodiscard]] std::span<const unsigned char> data(const ResourceEntry &res) const
        {
            if (header_.blockLayout == PackageHeader::kBlockPerResource)
                return decodeResource(res);
            decodeAll();
            return std::span<const unsigned char>{whole_}.subspan(res.offset, res.size);
        }

        [[nodiscard]] ResourceKind kind(const ResourceEntry &res) const { return detectKind(data(res)); }

        // сколько распакованных байт держит кэш пакета
        [[nodiscard]] std::size_t cachedBytes() const noexcept
        {
            std::size_t n = whole_.size();
            for (const auto &[index, bytes] : single_)
                n += bytes.size();
            return n;
        }

    private:
        static PackageHeader readHeader(std::span<const unsigned char> bytes)
        {
            FileReader r{bytes};
            return PackageHeader{r};
        }

        // blockLayout 0: весь пакет одним блоком (death: 28 МБ → 46 МБ)
        void decodeAll() const
        {
            if (!whole_.empty() || decodedSize_ == 0)
                return;

            std::vector<unsigned char> out(decodedSize_);
            FileReader r{bytes_};
            r.seek(header_.dataOffset);
            if (r.read_le<std::uint32_t>() != decodedSize_)
                throw std::runtime_error("OBPK: размер блока не равен сумме размеров ресурсов");
            inflateBlock(r.peek(r.remaining()), out);
            whole_ = std::move(out);
        }

        // blockLayout 1: только блок этого ресурса
        std::span<const unsigned char> decodeResource(const ResourceEntry &res) const
        {
            if (const auto it = single_.find(res.index); it != single_.end())
                return it->second;

            FileReader r{bytes_};
            r.seek(res.blockOffset);
            if (r.read_le<std::uint32_t>() != res.size)
                throw std::runtime_error("OBPK: у блока ресурса #" + std::to_string(res.index) +
                                         " размер не совпадает с таблицей");
            std::vector<unsigned char> out(res.size);
            inflateBlock(r.peek(r.remaining()), out);
            return single_.emplace(res.index, std::move(out)).first->second;
        }

        // распаковать один zlib-поток ровно в out (in может идти дальше конца потока)
        static void inflateBlock(std::span<const unsigned char> in, std::span<unsigned char> out)
        {
            z_stream zs{};
            if (inflateInit(&zs) != Z_OK)
                throw std::runtime_error("zlib: inflateInit");

            zs.next_in = const_cast<Bytef *>(in.data()); // zlib не меняет входные данные
            zs.avail_in = static_cast<uInt>(std::min<std::size_t>(in.size(), UINT_MAX));
            zs.next_out = out.data();
            zs.avail_out = static_cast<uInt>(out.size());

            const int rc = inflate(&zs, Z_FINISH);
            const auto produced = zs.total_out;
            inflateEnd(&zs);

            if (rc != Z_STREAM_END || produced != out.size())
                throw std::runtime_error("zlib: блок не распаковался (код " + std::to_string(rc) + ")");
        }

        std::span<const unsigned char> bytes_;
        PackageHeader header_;
        std::vector<std::uint64_t> references_;
        std::vector<ResourceEntry> resources_;
        std::unordered_multimap<std::uint64_t, std::size_t> byHash_;
        std::size_t decodedSize_ = 0;
        mutable std::vector<unsigned char> whole_;                                  // blockLayout 0
        mutable std::unordered_map<std::size_t, std::vector<unsigned char>> single_; // blockLayout 1
    };
} // namespace upak
