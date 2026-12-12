#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gltf
{
    // Материал для glTF: какие текстуры (номера из GlbWriter::addTexture) и как рисовать.
    struct MaterialInfo
    {
        std::string name;
        std::optional<std::size_t> baseColorTexture;
        std::optional<std::size_t> normalTexture;
        std::optional<std::size_t> emissiveTexture;
        bool alphaCutout = false; // альфа цвета вырезает дырки (волосы, рваная ткань)
        bool doubleSided = false;
        // цвет, на который умножается текстура (без неё — сам цвет), и непрозрачность: вода (0.117 0.119 0.122 0.9)
        std::array<float, 4> baseColor{1, 1, 1, 1};
        bool alphaBlend = false; // полупрозрачный: сквозь него видно дно (вода)
        float roughness = 0.8f;  // 0 — зеркало (вода), 1 — матовый
        // JSON-объект extras как есть: то, чего в glTF нет, — слои земли {"ds2TerrainLayers":[{"texture":3,"scale":200}]}
        std::string extras;
    };

    // Один кусок меша с одним материалом. Числа — номера accessor'ов из GlbWriter::add*.
    struct Primitive
    {
        std::size_t positions = 0;
        std::size_t normals = 0;
        std::size_t texcoords = 0;
        std::optional<std::size_t> tangents; // по 4 числа: направление и знак битангенты (±1)
        std::optional<std::size_t> colors;   // COLOR_0, по 4 числа: у земли — веса её материалов
        std::size_t indices = 0;
        std::optional<std::size_t> material;
        std::optional<std::size_t> texcoords1; // TEXCOORD_1: вторые UV — у смешивания двух текстур (material/vertex_blend.hpp)
    };

    // Собирает файл .glb (двоичный glTF 2.0): один файл, внутри и геометрия, и картинки.
    //
    //   gltf::GlbWriter glb;
    //   const auto pos = glb.addFloats(positions, 3, true);
    //   ...
    //   glb.addNode("body", glb.addMesh("body", {primitive}));
    //   glb.write("death.glb");
    //
    // Файл .glb:
    //   +0   "glTF", u32 версия (2), u32 длина всего файла
    //   +12  блок JSON: u32 длина, "JSON", текст (добит пробелами до кратности 4)
    //        блок BIN:  u32 длина, "BIN\0", данные (добиты нулями до кратности 4)
    // JSON описывает сцену: nodes → meshes → accessors → bufferViews → куски блока BIN.
    class GlbWriter
    {
    public:
        // числа float: components на элемент (2 — UV, 3 — позиция или нормаль).
        // withBounds — записать min/max (для позиций это обязательно).
        std::size_t addFloats(std::span<const float> values, std::size_t components, bool withBounds = false)
        {
            if (components < 1 || components > 4 || values.empty() || values.size() % components != 0)
                throw std::invalid_argument("glTF: неверное число значений для accessor");
            const auto view = addView(values.size() * 4, kArrayBuffer);
            for (const float value : values)
                put(std::bit_cast<std::uint32_t>(value));

            static constexpr std::array<std::string_view, 4> kTypes{"SCALAR", "VEC2", "VEC3", "VEC4"};
            std::string json = std::format(R"({{"bufferView":{},"componentType":5126,"count":{},"type":"{}")", view,
                                           values.size() / components, kTypes[components - 1]);
            if (withBounds)
            {
                std::array<float, 4> lo{}, hi{};
                for (std::size_t c = 0; c < components; ++c)
                    lo[c] = hi[c] = values[c];
                for (std::size_t i = 0; i < values.size(); ++i)
                {
                    lo[i % components] = (std::min)(lo[i % components], values[i]);
                    hi[i % components] = (std::max)(hi[i % components], values[i]);
                }
                json += R"(,"min":)" + list(std::span{lo}.first(components)) + R"(,"max":)" +
                        list(std::span{hi}.first(components));
            }
            accessors_.push_back(json + "}");
            return accessors_.size() - 1;
        }

        // индексы треугольников (u16)
        std::size_t addIndices(std::span<const std::uint16_t> indices)
        {
            if (indices.empty() || indices.size() % 3 != 0)
                throw std::invalid_argument("glTF: число индексов не кратно трём");
            const auto view = addView(indices.size() * 2, kElementArrayBuffer);
            for (const auto index : indices)
                put(index);
            accessors_.push_back(std::format(R"({{"bufferView":{},"componentType":5123,"count":{},"type":"SCALAR"}})",
                                             view, indices.size()));
            return accessors_.size() - 1;
        }

        // картинка PNG целиком внутри файла; возвращает номер текстуры
        std::size_t addTexture(std::string_view name, std::span<const unsigned char> png)
        {
            const auto view = addView(png.size(), 0);
            bin_.insert(bin_.end(), png.begin(), png.end());
            images_.push_back(std::format(R"({{"name":{},"bufferView":{},"mimeType":"image/png"}})", quote(name), view));
            textures_.push_back(std::format(R"({{"name":{},"sampler":0,"source":{}}})", quote(name), images_.size() - 1));
            return textures_.size() - 1;
        }

        std::size_t addMaterial(const MaterialInfo &m)
        {
            std::string json = std::format(R"({{"name":{},"pbrMetallicRoughness":{{"metallicFactor":0,"roughnessFactor":{})",
                                           quote(m.name), m.roughness);
            if (m.baseColor != std::array<float, 4>{1, 1, 1, 1})
                json += std::format(R"(,"baseColorFactor":[{},{},{},{}])", m.baseColor[0], m.baseColor[1], m.baseColor[2],
                                    m.baseColor[3]);
            if (m.baseColorTexture)
                json += std::format(R"(,"baseColorTexture":{{"index":{}}})", *m.baseColorTexture);
            json += "}";
            if (m.normalTexture)
                json += std::format(R"(,"normalTexture":{{"index":{}}})", *m.normalTexture);
            if (m.emissiveTexture)
                json += std::format(R"(,"emissiveTexture":{{"index":{}}},"emissiveFactor":[1,1,1])", *m.emissiveTexture);
            if (m.alphaBlend)
                json += R"(,"alphaMode":"BLEND")";
            else if (m.alphaCutout)
                json += R"(,"alphaMode":"MASK","alphaCutoff":0.5)";
            if (m.doubleSided)
                json += R"(,"doubleSided":true)";
            if (!m.extras.empty())
                json += R"(,"extras":)" + m.extras;
            materials_.push_back(json + "}");
            return materials_.size() - 1;
        }

        std::size_t addMesh(std::string_view name, std::span<const Primitive> primitives)
        {
            std::string json = std::format(R"({{"name":{},"primitives":[)", quote(name));
            for (std::size_t i = 0; i < primitives.size(); ++i)
            {
                const auto &p = primitives[i];
                json += std::format(R"({}{{"attributes":{{"POSITION":{},"NORMAL":{},"TEXCOORD_0":{})", i ? "," : "",
                                    p.positions, p.normals, p.texcoords);
                if (p.tangents)
                    json += std::format(R"(,"TANGENT":{})", *p.tangents);
                if (p.colors)
                    json += std::format(R"(,"COLOR_0":{})", *p.colors);
                if (p.texcoords1)
                    json += std::format(R"(,"TEXCOORD_1":{})", *p.texcoords1);
                json += std::format(R"(}},"indices":{})", p.indices);
                if (p.material)
                    json += std::format(R"(,"material":{})", *p.material);
                json += "}";
            }
            meshes_.push_back(json + "]}");
            return meshes_.size() - 1;
        }

        // узел сцены с мешем; все узлы — дети одного корневого
        // узел сцены с мешем, стоящий как записан
        void addNode(std::string_view name, std::size_t mesh)
        {
            nodes_.push_back(std::format(R"({{"name":{},"mesh":{}}})", quote(name), mesh));
        }

        // Узел сцены с мешем и своим местом: matrix — 16 чисел по столбцам (перенос, поворот, масштаб).
        // Один меш можно поставить в сцену много раз — геометрия в файле при этом одна.
        void addNode(std::string_view name, std::size_t mesh, std::span<const float, 16> matrix)
        {
            std::string numbers;
            for (std::size_t i = 0; i < matrix.size(); ++i)
                numbers += (i ? "," : "") + std::format("{}", matrix[i]);
            nodes_.push_back(std::format(R"({{"name":{},"mesh":{},"matrix":[{}]}})", quote(name), mesh, numbers));
        }

        [[nodiscard]] std::size_t nodeCount() const noexcept { return nodes_.size(); }
        [[nodiscard]] std::size_t textureCount() const noexcept { return textures_.size(); }

        // записывает файл; rootName — имя корневого узла. Возвращает размер файла.
        std::size_t write(const std::filesystem::path &path, std::string_view rootName) const
        {
            if (nodes_.empty())
                throw std::runtime_error("glTF: в сцене нет ни одного узла");

            // корневой узел идёт последним, его дети — все остальные
            std::string children;
            for (std::size_t i = 0; i < nodes_.size(); ++i)
                children += (i ? "," : "") + std::to_string(i);
            auto nodes = nodes_;
            nodes.push_back(std::format(R"({{"name":{},"children":[{}]}})", quote(rootName), children));

            std::string json = R"({"asset":{"version":"2.0","generator":"ds2parser"},"scene":0,)";
            json += std::format(R"("scenes":[{{"nodes":[{}]}}],)", nodes.size() - 1);
            json += section("nodes", nodes) + "," + section("meshes", meshes_) + "," + section("accessors", accessors_) +
                    "," + section("bufferViews", views_);
            if (!materials_.empty())
                json += "," + section("materials", materials_);
            if (!textures_.empty())
                json += "," + section("textures", textures_) + "," + section("images", images_) +
                        R"(,"samplers":[{"magFilter":9729,"minFilter":9987,"wrapS":10497,"wrapT":10497}])";
            json += std::format(R"(,"buffers":[{{"byteLength":{}}}]}})", bin_.size());
            json.resize((json.size() + 3) / 4 * 4, ' ');

            const std::size_t binPadded = (bin_.size() + 3) / 4 * 4;
            const std::size_t total = 12 + 8 + json.size() + 8 + binPadded;
            if (total > UINT32_MAX)
                throw std::runtime_error("glTF: файл больше 4 ГБ");

            std::vector<unsigned char> head;
            const auto u32 = [&](std::size_t v) {
                for (int shift = 0; shift < 32; shift += 8)
                    head.push_back(static_cast<unsigned char>(v >> shift));
            };
            std::ofstream out{path, std::ios::binary};
            if (!out)
                throw std::runtime_error("glTF: не удалось открыть " + path.string());
            u32(0x46546C67); // "glTF"
            u32(2);
            u32(total);
            u32(json.size());
            u32(0x4E4F534A); // "JSON"
            out.write(reinterpret_cast<const char *>(head.data()), static_cast<std::streamsize>(head.size()));
            out.write(json.data(), static_cast<std::streamsize>(json.size()));
            head.clear();
            u32(binPadded);
            u32(0x004E4942); // "BIN\0"
            out.write(reinterpret_cast<const char *>(head.data()), static_cast<std::streamsize>(head.size()));
            out.write(reinterpret_cast<const char *>(bin_.data()), static_cast<std::streamsize>(bin_.size()));
            static constexpr char kZeros[4]{};
            out.write(kZeros, static_cast<std::streamsize>(binPadded - bin_.size()));
            if (!out)
                throw std::runtime_error("glTF: ошибка записи " + path.string());
            return total;
        }

    private:
        static constexpr int kArrayBuffer = 34962;        // данные вершин
        static constexpr int kElementArrayBuffer = 34963; // индексы

        // новый кусок блока BIN (начало выравнивается на 4 байта); данные дописывает вызывающий
        std::size_t addView(std::size_t byteLength, int target)
        {
            bin_.resize((bin_.size() + 3) / 4 * 4);
            std::string json = std::format(R"({{"buffer":0,"byteOffset":{},"byteLength":{})", bin_.size(), byteLength);
            if (target)
                json += std::format(R"(,"target":{})", target);
            views_.push_back(json + "}");
            bin_.reserve(bin_.size() + byteLength);
            return views_.size() - 1;
        }

        // число в блок BIN, младший байт первым
        template <class T>
        void put(T value)
        {
            for (std::size_t i = 0; i < sizeof(T); ++i)
                bin_.push_back(static_cast<unsigned char>(value >> (8 * i)));
        }

        static std::string list(std::span<const float> values)
        {
            std::string out = "[";
            for (std::size_t i = 0; i < values.size(); ++i)
                out += std::format("{}{}", i ? "," : "", values[i]);
            return out + "]";
        }

        static std::string section(std::string_view name, const std::vector<std::string> &items)
        {
            std::string out = std::format(R"("{}":[)", name);
            for (std::size_t i = 0; i < items.size(); ++i)
                out += (i ? "," : "") + items[i];
            return out + "]";
        }

        // строка JSON в кавычках
        static std::string quote(std::string_view text)
        {
            std::string out = "\"";
            for (const char c : text)
            {
                if (c == '"' || c == '\\')
                    out += '\\', out += c;
                else if (static_cast<unsigned char>(c) < 0x20)
                    out += std::format("\\u{:04x}", static_cast<unsigned>(static_cast<unsigned char>(c)));
                else
                    out += c;
            }
            return out + "\"";
        }

        std::vector<unsigned char> bin_;
        std::vector<std::string> accessors_, views_, images_, textures_, materials_, meshes_, nodes_;
    };
} // namespace gltf
