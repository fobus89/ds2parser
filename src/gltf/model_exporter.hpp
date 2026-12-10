#pragma once

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <optional>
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
    // Пока не делается: скелет и веса (модель стоит в позе привязки); части типа Static
    // записаны в координатах своего узла скелета — без скелета они остаются как в файле.
    class ModelExporter
    {
    public:
        ModelExporter(const catalog::Catalog &cat, upak::Media &media) : query_{cat, media} {}

        ExportResult exportModel(std::string_view modelName, const std::filesystem::path &path,
                                 const ExportOptions &options = {})
        {
            using assets::AssetKind;
            using assets::Select;
            const auto model = query_.select(modelName,
                                             Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures);
            Run run{model, options, {}, {}, {}, {}};
            for (const auto &missing : model.missing)
                run.result.warnings.push_back("не найдено: " + missing);

            for (std::size_t i = 0; i < model.assets.size(); ++i)
                if (model.assets[i].kind == AssetKind::Mesh)
                    addMesh(run, i);

            run.result.textures = run.glb.textureCount();
            run.result.fileBytes = run.glb.write(path, model.model->name);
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
            GlbWriter glb;
            ExportResult result;
            std::unordered_map<std::size_t, std::size_t> materials; // номер ресурса-материала → материал glTF
            std::unordered_map<std::size_t, Texture> textures;      // номер ресурса-текстуры → текстура glTF
        };

        // части меша, названные в описании; описания нет — все части
        static std::vector<assets::PartVisual> visualsOf(const Run &run, std::size_t meshIndex)
        {
            std::vector<assets::PartVisual> out;
            const auto &meshName = run.model.assets[meshIndex].name;
            for (const auto description : run.model.parents(meshIndex, assets::AssetKind::Description))
            {
                FileReader r{run.model.assets[description].resource.data()};
                for (auto &visual : assets::readPartVisuals(obsp::bod::Document::parse(r)))
                    if (visual.meshName == meshName)
                        out.push_back(std::move(visual));
            }
            return out;
        }

        void addMesh(Run &run, std::size_t meshIndex)
        {
            const auto &asset = run.model.assets[meshIndex];
            const mesh::Mesh parsed{asset.resource.data()};

            auto visuals = visualsOf(run, meshIndex);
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
                addPart(run, meshIndex, parsed.parts[visual.meshId], label);
            }
        }

        void addPart(Run &run, std::size_t meshIndex, const mesh::Part &part, const std::string &label)
        {
            if (part.vertexCount == 0 || part.indexCount == 0)
                return;
            if (!run.options.effects && isEffect(run, meshIndex, part))
            {
                run.result.skipped.push_back(label + " — эффект");
                return;
            }

            std::vector<float> positions, normals, texcoords;
            positions.reserve(std::size_t{part.vertexCount} * 3);
            normals.reserve(std::size_t{part.vertexCount} * 3);
            texcoords.reserve(std::size_t{part.vertexCount} * 2);
            for (std::size_t i = 0; i < part.vertexCount; ++i)
            {
                const auto v = part.vertex(i);
                positions.insert(positions.end(), {-v.position[0], v.position[2], v.position[1]});
                normals.insert(normals.end(), {-v.normal[0], v.normal[2], v.normal[1]});
                texcoords.insert(texcoords.end(), {v.uv0[0], 1.0f + v.uv0[1]});
            }
            const auto positionAccessor = run.glb.addFloats(positions, 3, true);
            const auto normalAccessor = run.glb.addFloats(normals, 3);
            const auto texcoordAccessor = run.glb.addFloats(texcoords, 2);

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
                primitives.push_back({positionAccessor, normalAccessor, texcoordAccessor, run.glb.addIndices(indices),
                                      material(run, meshIndex, range.name, label)});
                run.result.triangles += range.indexCount / 3;
            }
            if (primitives.empty())
                return;

            run.glb.addNode(label, run.glb.addMesh(label, primitives));
            ++run.result.parts;
            run.result.vertices += part.vertexCount;
        }

        // ресурс-материал меша по имени; nullopt — не найден
        static std::optional<std::size_t> materialAsset(const Run &run, std::size_t meshIndex, const std::string &name)
        {
            for (const auto index : run.model.children(meshIndex, assets::AssetKind::Material))
                if (run.model.assets[index].name == name)
                    return index;
            return std::nullopt;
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
                const auto index = materialAsset(run, meshIndex, range.name);
                if (!index || !parseMaterial(run, *index).shader.starts_with("vfx_"))
                    return false;
            }
            return true;
        }

        // материал glTF для материала меша; nullopt — ресурс материала не найден
        std::optional<std::size_t> material(Run &run, std::size_t meshIndex, const std::string &name,
                                            const std::string &label)
        {
            const auto found = materialAsset(run, meshIndex, name);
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
            for (const auto index : run.model.children(materialIndex, assets::AssetKind::Texture))
            {
                if (run.model.assets[index].name != name)
                    continue;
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
            return {};
        }

        assets::AssetQuery query_;
    };
} // namespace gltf
