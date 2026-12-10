#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "asset_query.hpp"
#include "bod_document.hpp"
#include "catalog.hpp"
#include "gpu_mesh.hpp"
#include "gpu_texture.hpp"
#include "material.hpp"
#include "math.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "model_skeleton.hpp"
#include "part_placement.hpp"

namespace viewer
{
    struct SceneTexture
    {
        std::string name;
        GpuTexture texture;
    };

    struct SceneMaterial
    {
        std::string name;
        std::string shader;
        std::vector<std::pair<std::string, std::string>> textureNames; // параметр → имя текстуры, все из материала
        std::optional<std::size_t> diffuse;                            // номер в ModelScene::textures
        std::optional<std::size_t> emissive;
        bool doubleSided = false;
    };

    // кусок части с одним материалом
    struct DrawRange
    {
        std::size_t indexStart = 0;
        std::size_t indexCount = 0;
        std::optional<std::size_t> material; // номер в ModelScene::materials
    };

    struct ScenePart
    {
        std::string label;   // "armor/base_bodya #0"
        std::string refNode; // узел скелета из описания
        bool skinned = false;
        bool effect = false; // все материалы — шейдеры эффектов (vfx_*); по умолчанию скрыта
        bool visible = true;
        std::size_t vertexCount = 0;
        std::size_t triangleCount = 0;
        GpuMesh mesh;
        std::vector<DrawRange> ranges;
    };

    // Модель, загруженная на видеокарту. Живёт, пока выбрана в списке.
    struct ModelScene
    {
        const catalog::Entry *entry = nullptr;
        std::vector<ScenePart> parts;
        std::vector<SceneMaterial> materials;
        std::vector<SceneTexture> textures;
        std::vector<std::string> problems; // не найденные связи и то, что не загрузилось
        double loadMs = 0;
        std::size_t packagesOpened = 0;
        std::size_t unpackedBytes = 0;

        // коробка вокруг видимых частей; false — показывать нечего
        [[nodiscard]] bool bounds(Vec3 &lo, Vec3 &hi) const noexcept
        {
            bool any = false;
            for (const auto &part : parts)
            {
                if (!part.visible)
                    continue;
                const auto a = part.mesh.boundsMin(), b = part.mesh.boundsMax();
                lo = any ? Vec3{(std::min)(lo.x, a.x), (std::min)(lo.y, a.y), (std::min)(lo.z, a.z)} : a;
                hi = any ? Vec3{(std::max)(hi.x, b.x), (std::max)(hi.y, b.y), (std::max)(hi.z, b.z)} : b;
                any = true;
            }
            return any;
        }
    };

    // Строит ModelScene для строки каталога.
    //
    // Тяжёлые данные живут ровно столько, сколько нужны: пакеты открываются и распаковываются
    // при загрузке модели, меши и текстуры уходят на видеокарту, после чего распакованные
    // данные освобождаются. В памяти процесса остаётся только индекс (каталог).
    // Текстуры грузятся только те, что рисует вьювер: цвет и свечение.
    class SceneLoader
    {
    public:
        SceneLoader(const catalog::Catalog &cat, upak::Media &media, bool compressedTextures)
            : media_{media}, query_{cat, media}, compressedTextures_{compressedTextures}
        {
        }

        [[nodiscard]] ModelScene load(const catalog::Entry &entry)
        {
            using assets::AssetKind;
            using assets::Select;
            const auto start = std::chrono::steady_clock::now();
            media_.releasePackages();

            ModelScene scene;
            scene.entry = &entry;
            const auto model = query_.select(entry, Select::Descriptions | Select::Meshes | Select::Materials |
                                                        Select::Textures);
            for (const auto &missing : model.missing)
                scene.problems.push_back("не найдено: " + missing);

            Run run{model, scene, assets::ModelSkeleton{model}, {}, {}};
            for (std::size_t i = 0; i < model.assets.size(); ++i)
                if (model.assets[i].kind == AssetKind::Mesh)
                    addMesh(run, i);

            scene.packagesOpened = media_.openedCount();
            scene.unpackedBytes = media_.cachedBytes();
            media_.releasePackages();
            scene.loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            return scene;
        }

    private:
        struct Run
        {
            const assets::ModelAssets &model;
            ModelScene &scene;
            assets::ModelSkeleton skeleton;
            std::unordered_map<std::size_t, std::size_t> materials;                // ресурс → ModelScene::materials
            std::unordered_map<std::size_t, std::optional<std::size_t>> textures; // ресурс → ModelScene::textures
        };

        void addMesh(Run &run, std::size_t meshIndex)
        {
            const auto &asset = run.model.assets[meshIndex];
            try
            {
                const mesh::Mesh parsed{asset.resource.data()};
                auto visuals = assets::meshVisuals(run.model, meshIndex);
                if (visuals.empty())
                    for (std::uint32_t i = 0; i < parsed.parts.size(); ++i)
                        visuals.push_back({"", asset.name, i, ""});

                for (const auto &visual : visuals)
                {
                    const auto label = asset.via + " #" + std::to_string(visual.meshId);
                    if (visual.meshId >= parsed.parts.size())
                        run.scene.problems.push_back(label + ": в меше нет такой части");
                    else
                        addPart(run, meshIndex, parsed.parts[visual.meshId], label, visual.refNode);
                }
            }
            catch (const std::exception &ex)
            {
                run.scene.problems.push_back("меш " + asset.name + ": " + ex.what());
            }
        }

        void addPart(Run &run, std::size_t meshIndex, const mesh::Part &part, const std::string &label,
                     const std::string &refNode)
        {
            if (part.vertexCount == 0 || part.indexCount == 0)
                return;

            const auto descriptions = run.model.parents(meshIndex, assets::AssetKind::Description);
            const assets::PartPlacement placement{part, run.skeleton, descriptions.empty() ? meshIndex : descriptions.front(),
                                                  refNode};
            if (!placement.problem().empty())
                run.scene.problems.push_back(label + ": " + placement.problem());

            ScenePart out{label, refNode, part.kind == mesh::Part::Kind::Skinned, !part.materials.empty(), true,
                          part.vertexCount, part.triangleCount(), GpuMesh{part, placement}, {}};
            for (const auto &range : part.materials)
            {
                const auto index = material(run, meshIndex, range.name, label);
                out.effect = out.effect && index && run.scene.materials[*index].shader.starts_with("vfx_");
                if (range.indexCount != 0 && std::size_t{range.indexStart} + range.indexCount <= part.indexCount)
                    out.ranges.push_back({range.indexStart, range.indexCount, index});
            }
            out.visible = !out.effect;
            run.scene.parts.push_back(std::move(out));
        }

        std::optional<std::size_t> material(Run &run, std::size_t meshIndex, const std::string &name,
                                            const std::string &label)
        {
            const auto found = run.model.child(meshIndex, assets::AssetKind::Material, name);
            if (!found)
            {
                run.scene.problems.push_back(label + ": материал " + name + " не найден");
                return std::nullopt;
            }
            if (const auto it = run.materials.find(*found); it != run.materials.end())
                return it->second;

            SceneMaterial out;
            out.name = name;
            try
            {
                FileReader r{run.model.assets[*found].resource.data()};
                const material::Material parsed{obsp::bod::Document::parse(r)};
                out.shader = parsed.shader;
                out.textureNames = parsed.textures;
                out.doubleSided = parsed.shader.find("2sided") != std::string::npos;
                for (const auto &[parameter, textureName] : parsed.textures)
                {
                    auto *slot = parameter.starts_with("DiffuseMap")    ? &out.diffuse
                                 : parameter.starts_with("EmissiveMap") ? &out.emissive
                                                                        : nullptr;
                    if (slot && !*slot)
                        *slot = texture(run, *found, textureName);
                }
            }
            catch (const std::exception &ex)
            {
                run.scene.problems.push_back("материал " + name + ": " + ex.what());
            }
            run.scene.materials.push_back(std::move(out));
            return run.materials.emplace(*found, run.scene.materials.size() - 1).first->second;
        }

        std::optional<std::size_t> texture(Run &run, std::size_t materialIndex, const std::string &name)
        {
            const auto found = run.model.child(materialIndex, assets::AssetKind::Texture, name);
            if (!found)
                return std::nullopt;
            if (const auto it = run.textures.find(*found); it != run.textures.end())
                return it->second;

            std::optional<std::size_t> out;
            try
            {
                run.scene.textures.push_back({name, GpuTexture{run.model.assets[*found].resource.data(), compressedTextures_}});
                out = run.scene.textures.size() - 1;
            }
            catch (const std::exception &ex)
            {
                run.scene.problems.push_back("текстура " + name + ": " + ex.what());
            }
            return run.textures.emplace(*found, out).first->second;
        }

        upak::Media &media_;
        assets::AssetQuery query_;
        bool compressedTextures_ = true;
    };
} // namespace viewer
