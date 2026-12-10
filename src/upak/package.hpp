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
    //   referenceCount × u64   хеши имён пакетов, на которые ссылается этот (nameHash имени пакета)
    //   resourceCount × u64    хеши имён ресурсов (resourceNameHash)
    //   ...                    до tableOffset — данные, назначение которых не установлено
    // На tableOffset (tableLength байт):
    //   resourceCount × (u32 size, u32 metadataLength, metadata)
    //   resourceCount × u32    назначение не установлено
    // На dataOffset — блоки: u32 размер после распаковки, затем zlib-поток.
    //   Распакованные блоки подряд дают данные всех ресурсов в порядке таблицы.
    //   У пакета death блок один: 28 МБ сжатых → 46 МБ данных.
    //
    // Пакет не владеет байтами: они лежат в отображённом в память media.upak.
    // Распаковка тяжёлая, поэтому делается один раз — при первом запросе данных.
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
            r.skip(std::size_t{header_.resourceCount} * 4);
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

        // распакованные данные ресурса; первый вызов распаковывает весь пакет
        [[nodiscard]] std::span<const unsigned char> data(const ResourceEntry &res) const
        {
            decode();
            return std::span<const unsigned char>{decoded_}.subspan(res.offset, res.size);
        }

        [[nodiscard]] ResourceKind kind(const ResourceEntry &res) const { return detectKind(data(res)); }

        [[nodiscard]] bool isDecoded() const noexcept { return decoded_.size() == decodedSize_ && decodedSize_ != 0; }

        // Распаковать заранее. Повторный вызов ничего не делает.
        // Объект не потокобезопасен: распаковка меняет внутренний кэш.
        void decode() const
        {
            if (isDecoded() || decodedSize_ == 0)
                return;

            std::vector<unsigned char> out(decodedSize_);
            std::size_t written = 0;
            FileReader r{bytes_};
            r.seek(header_.dataOffset);
            while (written < decodedSize_)
            {
                const auto expected = r.read_le<std::uint32_t>();
                if (expected == 0 || expected > decodedSize_ - written)
                    throw std::runtime_error("OBPK: неверный размер блока " + std::to_string(expected));

                const auto in = r.peek(r.remaining());
                const auto consumed = inflateBlock(in, std::span{out}.subspan(written, expected));
                r.skip(consumed);
                written += expected;
            }
            decoded_ = std::move(out);
        }

    private:
        static PackageHeader readHeader(std::span<const unsigned char> bytes)
        {
            FileReader r{bytes};
            return PackageHeader{r};
        }

        // распаковать один zlib-поток ровно в out; вернуть, сколько сжатых байт он занял
        static std::size_t inflateBlock(std::span<const unsigned char> in, std::span<unsigned char> out)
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
            const auto consumed = zs.total_in;
            inflateEnd(&zs);

            if (rc != Z_STREAM_END || produced != out.size())
                throw std::runtime_error("zlib: блок не распаковался (код " + std::to_string(rc) + ")");
            return consumed;
        }

        std::span<const unsigned char> bytes_;
        PackageHeader header_;
        std::vector<std::uint64_t> references_;
        std::vector<ResourceEntry> resources_;
        std::unordered_multimap<std::uint64_t, std::size_t> byHash_;
        std::size_t decodedSize_ = 0;
        mutable std::vector<unsigned char> decoded_; // кэш распакованных данных
    };
} // namespace upak
