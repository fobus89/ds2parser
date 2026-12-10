#pragma once

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "asset_query.hpp"
#include "bod_document.hpp"
#include "catalog.hpp"
#include "dds_decoder.hpp"
#include "glb_writer.hpp"
#include "material.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "part_placement.hpp"
#include "part_visual.hpp"
#include "png_encoder.hpp"

namespace gltf
{
    // Что получилось при экспорте.
    struct ExportResult
    {
        std::size_t parts = 0;     // частей мешей (узлов сцены)
        std::size_t vertices = 0;
        std::size_t triangles = 0;
        std::size_t textures = 0;
        std::size_t fileBytes = 0;
        std::vector<std::string> skipped;  // части, не попавшие в файл по настройкам (см. ExportOptions)
        std::vector<std::string> warnings; // что не получилось и почему
    };

    struct ExportOptions
    {
        // Части-эффекты: все их материалы — шейдеры эффектов (vfx_*). У Смерти это огромные
        // призрачные руки Жнеца: в игре они видны только в облике Жнеца, а в файле висят над моделью.
        bool effects = false;
    };

    // Модель из каталога → файл .glb, который открывается в Blender.
    //
    //   gltf::ModelExporter exporter{cat, media};
    //   const auto result = exporter.exportModel("Death", "death.glb");
    //
    // Что делает:
    //   берёт ресурсы модели через assets::AssetQuery (описания, меши, материалы, текстуры);
    //   из каждого меша — части, названные в описании (Visuals: MeshName + MeshID);
    //   на каждую часть — узел сцены, на каждый материал части — свой кусок с текстурами.
    //
    // Пересчёт из игры в glTF:
    //   оси: в игре Z вверх и лицо смотрит по +Y; в glTF Y вверх, лицо по +Z → (x, y, z) → (-x, z, y);
    //   UV: v → 1 + v (в файле v лежит в [-1, 0]);
    //   треугольники: в игре обход по часовой стрелке, в glTF — против, меняем местами две вершины;
    //   текстуры: DXT → PNG (Blender не читает DDS внутри glTF).
    //
    // Модель выгружается в позе покоя скелета (assets::PartPlacement): статичные части стоят
    // на своих узлах, части с костями пересчитаны через кости. Сам скелет и веса в файл не пишутся.
    class ModelExporter
    {
    public:
        ModelExporter(const catalog::Catalog &cat, upak::Media &media) : cat_{cat}, query_{cat, media} {}

        // модель по имени из каталога (точное совпадение — первым)
        ExportResult exportModel(std::string_view modelName, const std::filesystem::path &path,
                                 const ExportOptions &options = {})
        {
            const auto found = cat_.search(modelName);
            if (found.empty())
                throw std::runtime_error("glTF: модель " + std::string(modelName) + " не найдена");
            return exportModel(*found.front(), path, options);
        }

        ExportResult exportModel(const catalog::Entry &entry, const std::filesystem::path &path,
                                 const ExportOptions &options = {})
        {
            using assets::AssetKind;
            using assets::Select;
            const auto model = query_.select(entry,
                                             Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures);
            Run run{model, options, assets::ModelSkeleton{model}, {}, {}, {}, {}};
            for (const auto &missing : model.missing)
                run.result.warnings.push_back("не найдено: " + missing);

            for (std::size_t i = 0; i < model.assets.size(); ++i)
                if (model.assets[i].kind == AssetKind::Mesh)
                    addMesh(run, i);

            run.result.textures = run.glb.textureCount();
            run.result.fileBytes = run.glb.write(path, entry.name);
            return std::move(run.result);
        }

    private:
        struct Texture
        {
            std::optional<std::size_t> index; // номер текстуры glTF
            bool hasAlpha = false;
        };

        struct Run
        {
            const assets::ModelAssets &model;
            ExportOptions options;
            assets::ModelSkeleton skeleton;
            GlbWriter glb;
            ExportResult result;
            std::unordered_map<std::size_t, std::size_t> materials; // номер ресурса-материала → материал glTF
            std::unordered_map<std::size_t, Texture> textures;      // номер ресурса-текстуры → текстура glTF
        };

        void addMesh(Run &run, std::size_t meshIndex)
        {
            const auto &asset = run.model.assets[meshIndex];
            const mesh::Mesh parsed{asset.resource.data()};

            auto visuals = assets::meshVisuals(run.model, meshIndex);
            if (visuals.empty())
                for (std::uint32_t i = 0; i < parsed.parts.size(); ++i)
                    visuals.push_back({"", asset.name, i, ""});

            for (const auto &visual : visuals)
            {
                const auto label = asset.via + " #" + std::to_string(visual.meshId) +
                                   (visual.refNode.empty() ? "" : " (" + visual.refNode + ")");
                if (visual.meshId >= parsed.parts.size())
                {
                    run.result.warnings.push_back(label + ": в меше нет такой части");
                    continue;
                }
                addPart(run, meshIndex, parsed.parts[visual.meshId], label, visual.refNode);
            }
        }

        void addPart(Run &run, std::size_t meshIndex, const mesh::Part &part, const std::string &label,
                     const std::string &refNode)
        {
            if (part.vertexCount == 0 || part.indexCount == 0)
                return;
            if (!run.options.effects && isEffect(run, meshIndex, part))
            {
                run.result.skipped.push_back(label + " — эффект");
                return;
            }

            const auto descriptions = run.model.parents(meshIndex, assets::AssetKind::Description);
            const assets::PartPlacement placement{part, run.skeleton, descriptions.empty() ? meshIndex : descriptions.front(),
                                                  refNode};
            if (!placement.problem().empty())
                run.result.warnings.push_back(label + ": " + placement.problem());

            // Касательные берутся из меша как есть: проверено, что у них тот же уговор, что в glTF
            // (касательная идёт вдоль u, а cross(нормаль, касательная) × знак — вверх по картинке).
            std::vector<float> positions, normals, texcoords, tangents;
            positions.reserve(std::size_t{part.vertexCount} * 3);
            normals.reserve(std::size_t{part.vertexCount} * 3);
            texcoords.reserve(std::size_t{part.vertexCount} * 2);
            tangents.reserve(std::size_t{part.vertexCount} * 4);
            bool tangentsValid = true;
            for (std::size_t i = 0; i < part.vertexCount; ++i)
            {
                const auto v = part.vertex(i);
                math3d::Vec3 p{}, n{}, t{};
                placement.apply(v, p, n, t);
                n = math3d::normalize(n);
                t = math3d::normalize(t);
                positions.insert(positions.end(), {-p.x, p.z, p.y});
                normals.insert(normals.end(), {-n.x, n.z, n.y});
                texcoords.insert(texcoords.end(), {v.uv0[0], 1.0f + v.uv0[1]});
                tangents.insert(tangents.end(), {-t.x, t.z, t.y, v.tangent[3]});
                tangentsValid = tangentsValid && (v.tangent[3] == 1.0f || v.tangent[3] == -1.0f) &&
                                math3d::length(t) > 0.5f && math3d::length(n) > 0.5f;
            }
            const auto positionAccessor = run.glb.addFloats(positions, 3, true);
            const auto normalAccessor = run.glb.addFloats(normals, 3);
            const auto texcoordAccessor = run.glb.addFloats(texcoords, 2);
            // касательные пишутся, только если они есть у всех вершин части
            const auto tangentAccessor = tangentsValid ? std::optional{run.glb.addFloats(tangents, 4)} : std::nullopt;

            std::vector<Primitive> primitives;
            for (const auto &range : part.materials)
            {
                if (range.indexCount == 0)
                    continue;
                if (std::uint64_t{range.indexStart} + range.indexCount > part.indexCount || range.indexCount % 3 != 0)
                {
                    run.result.warnings.push_back(label + ": у материала " + range.name + " неверный диапазон индексов");
                    continue;
                }
                std::vector<std::uint16_t> indices(range.indexCount);
                for (std::size_t i = 0; i < range.indexCount; i += 3)
                {
                    indices[i] = part.index(range.indexStart + i);
                    indices[i + 1] = part.index(range.indexStart + i + 2); // меняем обход
                    indices[i + 2] = part.index(range.indexStart + i + 1);
                }
                primitives.push_back({positionAccessor, normalAccessor, texcoordAccessor, tangentAccessor,
                                      run.glb.addIndices(indices), material(run, meshIndex, range.name, label)});
                run.result.triangles += range.indexCount / 3;
            }
            if (primitives.empty())
                return;

            run.glb.addNode(label, run.glb.addMesh(label, primitives));
            ++run.result.parts;
            run.result.vertices += part.vertexCount;
        }

        static material::Material parseMaterial(const Run &run, std::size_t index)
        {
            FileReader r{run.model.assets[index].resource.data()};
            return material::Material{obsp::bod::Document::parse(r)};
        }

        // все материалы части — шейдеры эффектов (vfx_*)
        static bool isEffect(const Run &run, std::size_t meshIndex, const mesh::Part &part)
        {
            if (part.materials.empty())
                return false;
            for (const auto &range : part.materials)
            {
                const auto index = run.model.child(meshIndex, assets::AssetKind::Material, range.name);
                if (!index || !parseMaterial(run, *index).shader.starts_with("vfx_"))
                    return false;
            }
            return true;
        }

        // материал glTF для материала меша; nullopt — ресурс материала не найден
        std::optional<std::size_t> material(Run &run, std::size_t meshIndex, const std::string &name,
                                            const std::string &label)
        {
            const auto found = run.model.child(meshIndex, assets::AssetKind::Material, name);
            if (!found)
            {
                run.result.warnings.push_back(label + ": материал " + name + " не найден");
                return std::nullopt;
            }
            const auto index = *found;
            if (const auto it = run.materials.find(index); it != run.materials.end())
                return it->second;

            const auto parsed = parseMaterial(run, index);
            MaterialInfo info;
            info.name = name;
            info.doubleSided = parsed.shader.find("2sided") != std::string::npos;
            for (const auto &[parameter, textureName] : parsed.textures)
            {
                auto *slot = parameter.starts_with("DiffuseMap")    ? &info.baseColorTexture
                             : parameter.starts_with("NormalMap")   ? &info.normalTexture
                             : parameter.starts_with("EmissiveMap") ? &info.emissiveTexture
                                                                    : nullptr;
                if (!slot || *slot)
                    continue;
                const auto texture = this->texture(run, index, textureName);
                *slot = texture.index;
                if (slot == &info.baseColorTexture)
                    info.alphaCutout = texture.hasAlpha;
            }
            return run.materials.emplace(index, run.glb.addMaterial(info)).first->second;
        }

        // текстура glTF для текстуры материала; без номера — не найдена или формат не поддержан
        Texture texture(Run &run, std::size_t materialIndex, const std::string &name)
        {
            const auto found = run.model.child(materialIndex, assets::AssetKind::Texture, name);
            if (!found)
                return {};
            const auto index = *found;
            if (const auto it = run.textures.find(index); it != run.textures.end())
                return it->second;

            Texture result;
            try
            {
                const auto image = texture::decodeDds(run.model.assets[index].resource.data());
                result.hasAlpha = image.hasAlpha;
                result.index = run.glb.addTexture(name, texture::encodePng(image));
            }
            catch (const std::exception &ex)
            {
                run.result.warnings.push_back("текстура " + name + ": " + ex.what());
            }
            return run.textures.emplace(index, result).first->second;
        }

        const catalog::Catalog &cat_;
        assets::AssetQuery query_;
    };
} // namespace gltf
