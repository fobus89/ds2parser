#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "alpha_meaning.hpp"
#include "asset_query.hpp"
#include "bod_document.hpp"
#include "catalog.hpp"
#include "clip_header.hpp"
#include "file_reader.hpp"
#include "ground_query.hpp"
#include "helper_shader.hpp"
#include "load_options.hpp"
#include "material.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "model_scene.hpp"
#include "model_skeleton.hpp"
#include "part_placement.hpp"
#include "placed_query.hpp"
#include "placement.hpp"
#include "resource_entry.hpp"
#include "room_ground.hpp"
#include "room_objects.hpp"

namespace viewer
{
    // Строит ModelScene для строки каталога: модели или комнаты, по желанию — вместе с соседними комнатами.
    // В комнату ставится и то, что расставлено в ней по worlds.bin (лестницы, двери, предметы),
    // а под неё подкладывается земля — куски плиток ландшафта.
    //
    // Тяжёлые данные живут ровно столько, сколько нужны: пакеты открываются и распаковываются
    // при загрузке, меши и текстуры уходят на видеокарту, после чего распакованные данные
    // освобождаются. В памяти процесса остаётся только индекс (каталог).
    // Ничего не грузится дважды: меш, материал и текстура узнаются по ресурсу пакета, поэтому
    // дерево, стоящее в десяти местах и в трёх комнатах, лежит на видеокарте один раз.
    // Текстуры грузятся те, что рисует вьювер: цвет, свечение, карты нормалей и блеска.
    // Клипы анимаций копируются в сцену в сжатом виде.
    class SceneLoader
    {
    public:
        // objects — что расставлено в комнатах, ground — какие плитки земли у комнат (оба из worlds.bin);
        // nullptr — комнаты грузятся без этого
        SceneLoader(const catalog::Catalog &cat, upak::Media &media, bool compressedTextures,
                    world::RoomObjects *objects = nullptr, const world::RoomGround *ground = nullptr)
            : media_{media}, query_{cat, media}, placed_{cat, query_}, groundQuery_{cat, media}, objects_{objects},
              ground_{ground}, compressedTextures_{compressedTextures}
        {
        }

        // entry — что выбрано; neighbours — соседние комнаты, которые показать вместе с ней
        [[nodiscard]] ModelScene load(const catalog::Entry &entry, std::span<const catalog::Entry *const> neighbours = {},
                                      LoadOptions options = {})
        {
            const auto start = std::chrono::steady_clock::now();
            media_.releasePackages();

            ModelScene scene;
            scene.entry = &entry;
            scene.withPlaced = options.placed && objects_;
            scene.withGround = options.ground && ground_;
            scene.skeletons.reserve(1 + neighbours.size());
            Shared shared{scene, {}, {}, {}, {}, {}, {}, {}};
            addModel(shared, entry, "");
            for (const auto *neighbour : neighbours)
            {
                try
                {
                    addModel(shared, *neighbour, neighbour->name + ": ");
                    ++scene.neighboursLoaded;
                }
                catch (const std::exception &ex) // сосед не загрузился — выбранная комната всё равно видна
                {
                    scene.problems.push_back(neighbour->name + ": " + ex.what());
                }
            }
            if (scene.withPlaced)
                for (const auto &room : entry.objectRooms) // регионы локации без своей геометрии
                    addPlaced(shared, room, room + ": ");
            if (scene.withGround)
                addGround(shared);
            addClips(scene, entry);

            scene.packagesOpened = media_.openedCount();
            scene.unpackedBytes = media_.cachedBytes();
            media_.releasePackages();
            scene.loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            return scene;
        }

    private:
        // Предмет, который расставлен в мире (лестница, дверь): его ресурсы и скелет читаются один раз,
        // а в сцену он ставится столько раз, сколько стоит в комнатах.
        struct Prototype
        {
            assets::ModelAssets model;
            assets::ModelSkeleton skeleton;
        };

        // общее на всю сцену: что уже лежит на видеокарте (ключ — ресурс пакета)
        struct Shared
        {
            ModelScene &scene;
            std::map<std::pair<const upak::ResourceEntry *, std::uint32_t>, std::size_t> meshes; // ресурс и номер части
            std::unordered_map<const upak::ResourceEntry *, std::size_t> materials;
            std::unordered_map<const upak::ResourceEntry *, std::optional<std::size_t>> textures;
            std::map<std::string, std::unique_ptr<Prototype>> prototypes; // пусто — у предмета нет геометрии
            // для земли: коробка геометрии комнат (без расставленного), их мир и плитки
            assets::Bounds roomBounds;
            std::string world;
            std::vector<std::array<std::int32_t, 2>> tiles;
        };

        // одна запись каталога, которая сейчас добавляется в сцену
        struct Run
        {
            Shared &shared;
            const assets::ModelAssets &model;
            std::size_t skeleton = 0; // номер в ModelScene::skeletons
            std::string prefix;       // чем начинать сообщения о проблемах (имя соседней комнаты)
            std::string name;         // имя частей расставленного предмета ("Z1_Stair_B_STR_256x256_A_03"); пусто — по мешу

            void problem(const std::string &text) const { shared.scene.problems.push_back(prefix + text); }
        };

        void addModel(Shared &shared, const catalog::Entry &entry, std::string prefix)
        {
            using assets::Select;
            const auto model = query_.select(entry, Select::Descriptions | Select::Meshes | Select::Materials |
                                                        Select::Textures);
            shared.scene.skeletons.emplace_back(model);
            const Run run{shared, model, shared.scene.skeletons.size() - 1, std::move(prefix), {}};
            for (const auto &missing : model.missing)
                run.problem("не найдено: " + missing);
            const auto firstPart = shared.scene.parts.size();
            for (std::size_t i = 0; i < model.assets.size(); ++i)
                if (model.assets[i].kind == assets::AssetKind::Mesh)
                    addMesh(run, i);
            if (entry.kind != catalog::Entry::Kind::Room)
                return;
            if (shared.scene.withGround)
                noteGround(shared, entry, firstPart);
            if (shared.scene.withPlaced)
                addPlaced(shared, entry.name, run.prefix);
        }

        // запомнить для земли: где стоит комната (коробка её частей, начиная с firstPart) и какие плитки ей нужны
        void noteGround(Shared &shared, const catalog::Entry &room, std::size_t firstPart) const
        {
            const auto *ground = ground_->of(room.name);
            if (!ground || ground->tiles.empty() || (!shared.world.empty() && shared.world != ground->world))
                return; // у комнаты нет земли (подземелье) или она из другого мира, чем уже загруженные
            shared.world = ground->world;
            for (const auto &tile : ground->tiles)
                if (std::ranges::find(shared.tiles, tile) == shared.tiles.end())
                    shared.tiles.push_back(tile);
            for (std::size_t i = firstPart; i < shared.scene.parts.size(); ++i)
            {
                shared.roomBounds.add(shared.scene.parts[i].boundsMin);
                shared.roomBounds.add(shared.scene.parts[i].boundsMax);
            }
        }

        // Земля под загруженными комнатами: куски плиток — отдельные части сцены, уже в координатах мира.
        // Клетки куска с одним материалом — один DrawRange с его текстурой.
        void addGround(Shared &shared)
        {
            auto &scene = shared.scene;
            const auto ground = groundQuery_.select(shared.world, shared.tiles, shared.roomBounds);
            for (const auto &missing : ground.missing)
                scene.problems.push_back("не найдено: " + missing);

            std::vector<std::size_t> materials; // материал земли → номер в scene.materials
            for (const auto &material : ground.materials)
            {
                SceneMaterial out;
                out.name = material.description.name;
                out.shader = "земля";
                out.opaque = true;
                if (material.diffuse)
                {
                    out.textureNames.emplace_back("DifEmisMap", material.description.diffuse);
                    out.diffuse = texture(shared, *material.diffuse, material.description.diffuse, true, "");
                }
                materials.push_back(scene.materials.size());
                scene.materials.push_back(std::move(out));
            }
            for (const auto &patch : ground.patches)
            {
                scene.meshes.emplace_back(patch.mesh.vertices, patch.mesh.indices);
                ScenePart part{patch.label, {}, false, false, true, patch.mesh.vertexCount(), patch.mesh.indices.size() / 3,
                               scene.meshes.size() - 1, assets::PartPlacement{}, patch.mesh.boundsMin, patch.mesh.boundsMax, {}};
                for (const auto &range : patch.mesh.ranges)
                    part.ranges.push_back({range.indexStart, range.indexCount, materials[patch.materials[range.layer]]});
                scene.parts.push_back(std::move(part));
                ++scene.groundPatches;
            }
        }

        // всё, что расставлено в комнате: лестницы, двери, статуи, мелкие предметы
        void addPlaced(Shared &shared, std::string_view room, const std::string &prefix)
        {
            for (const auto &placement : objects_->of(room))
            {
                const auto *prototype = this->prototype(shared, placement, prefix);
                if (!prototype)
                    continue;
                ++shared.scene.placed;
                shared.scene.skeletons.push_back(prototype->skeleton.placedAt(placement.matrix));
                const Run run{shared, prototype->model, shared.scene.skeletons.size() - 1, prefix + placement.name + ": ",
                              placement.name};
                for (std::size_t i = 0; i < prototype->model.assets.size(); ++i)
                    if (prototype->model.assets[i].kind == assets::AssetKind::Mesh)
                        addMesh(run, i);
            }
        }

        // Ресурсы расставленного предмета (читаются один раз на сцену); nullptr — показывать нечего.
        const Prototype *prototype(Shared &shared, const world::Placement &placement, const std::string &prefix)
        {
            using assets::Select;
            const auto key = placed_.key(placement);
            if (key.empty())
                return nullptr;
            const auto [slot, isNew] = shared.prototypes.try_emplace(key);
            if (!isNew)
                return slot->second.get();
            try
            {
                auto model = placed_.select(placement, Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures);
                for (const auto &missing : model.missing)
                    shared.scene.problems.push_back(prefix + "не найдено: " + missing);
                if (model.count(assets::AssetKind::Mesh) != 0)
                {
                    assets::ModelSkeleton skeleton{model};
                    slot->second = std::make_unique<Prototype>(std::move(model), std::move(skeleton));
                }
            }
            catch (const std::exception &ex)
            {
                shared.scene.problems.push_back(prefix + placement.name + ": " + ex.what());
            }
            return slot->second.get();
        }

        void addMesh(const Run &run, std::size_t meshIndex)
        {
            const auto &asset = run.model.assets[meshIndex];
            try
            {
                const mesh::Mesh parsed{asset.resource.data()};
                auto visuals = assets::meshVisuals(run.model, meshIndex);
                if (visuals.empty()) // описание частей не называет: рисуются все, место — по первому описанию или самому мешу
                {
                    const auto descriptions = run.model.parents(meshIndex, assets::AssetKind::Description);
                    const auto owner = descriptions.empty() ? meshIndex : descriptions.front();
                    for (std::uint32_t i = 0; i < parsed.parts.size(); ++i)
                        visuals.push_back({"", asset.name, i, "", 0, owner});
                }

                for (const auto &visual : visuals)
                {
                    const auto label = (run.name.empty() ? asset.via : run.name) + " #" + std::to_string(visual.meshId);
                    if (visual.meshId >= parsed.parts.size())
                        run.problem(label + ": в меше нет такой части");
                    else
                        addPart(run, meshIndex, visual, parsed.parts[visual.meshId], label);
                }
            }
            catch (const std::exception &ex)
            {
                run.problem("меш " + asset.name + ": " + ex.what());
            }
        }

        void addPart(const Run &run, std::size_t meshIndex, const assets::PartVisual &visual, const mesh::Part &part,
                     const std::string &label)
        {
            const auto meshId = visual.meshId;
            if (part.vertexCount == 0 || part.indexCount == 0)
                return;
            auto &scene = run.shared.scene;

            assets::PartPlacement placement{part, scene.skeletons[run.skeleton], visual.description, visual.refNode};
            if (!placement.problem().empty())
                run.problem(label + ": " + placement.problem());

            // геометрия уходит на видеокарту один раз, даже если часть стоит в сцене много раз
            const auto *resource = run.model.assets[meshIndex].resource.entry;
            const auto [slot, isNew] = run.shared.meshes.try_emplace({resource, meshId}, scene.meshes.size());
            if (isNew)
                scene.meshes.emplace_back(part);

            ScenePart out{label, visual.refNode, part.kind == mesh::Part::Kind::Skinned, !part.materials.empty(), true,
                          part.vertexCount, part.triangleCount(), slot->second, std::move(placement), {}, {}, {}};
            for (std::size_t i = 0; i < part.vertexCount; ++i)
            {
                Vec3 p{}, normal{}, tangent{};
                out.placement.apply(part.vertex(i), p, normal, tangent);
                if (i == 0)
                    out.boundsMin = out.boundsMax = p;
                out.boundsMin = {(std::min)(out.boundsMin.x, p.x), (std::min)(out.boundsMin.y, p.y), (std::min)(out.boundsMin.z, p.z)};
                out.boundsMax = {(std::max)(out.boundsMax.x, p.x), (std::max)(out.boundsMax.y, p.y), (std::max)(out.boundsMax.z, p.z)};
            }
            for (const auto &range : part.materials)
            {
                const auto index = material(run, meshIndex, range.name, label);
                if (index && scene.materials[*index].greyPlane)
                    continue; // серая плоскость-заглушка внутри общего меша комнаты
                out.effect = out.effect && index && material::isHelperShader(scene.materials[*index].shader);
                if (range.indexCount != 0 && std::size_t{range.indexStart} + range.indexCount <= part.indexCount)
                    out.ranges.push_back({range.indexStart, range.indexCount, index});
            }
            if (out.ranges.empty() && !part.materials.empty())
                return; // вся часть — заглушка
            out.visible = !out.effect;
            scene.parts.push_back(std::move(out));
        }

        std::optional<std::size_t> material(const Run &run, std::size_t meshIndex, const std::string &name,
                                            const std::string &label)
        {
            auto &scene = run.shared.scene;
            const auto found = run.model.child(meshIndex, assets::AssetKind::Material, name);
            if (!found)
            {
                run.problem(label + ": материал " + name + " не найден");
                return std::nullopt;
            }
            const auto &resource = run.model.assets[*found].resource;
            if (const auto it = run.shared.materials.find(resource.entry); it != run.shared.materials.end())
                return it->second;

            SceneMaterial out;
            out.name = name;
            try
            {
                FileReader r{resource.data()};
                const material::Material parsed{obsp::bod::Document::parse(r)};
                out.shader = parsed.shader;
                out.textureNames = parsed.textures;
                out.doubleSided = parsed.shader.find("2sided") != std::string::npos;
                out.opaque = !material::alphaIsCutout(parsed.shader);
                for (const auto &[parameter, textureName] : parsed.textures)
                {
                    const bool color = parameter.starts_with("DiffuseMap") || parameter.starts_with("EmissiveMap");
                    out.greyPlane = out.greyPlane || (parameter.starts_with("DiffuseMap") && material::isGreyPlaneTexture(textureName));
                    auto *slot = parameter.starts_with("DiffuseMap")    ? &out.diffuse
                                 : parameter.starts_with("EmissiveMap") ? &out.emissive
                                 : parameter.starts_with("NormalMap")   ? &out.normal
                                 : parameter.starts_with("SpecularMap") ? &out.specular
                                                                        : nullptr;
                    if (slot && !*slot)
                        *slot = texture(run, *found, textureName, color);
                }
                if (const auto *value = parsed.vector("SpecularColor1"))
                    out.specularColor = {(*value)[0], (*value)[1], (*value)[2]};
                if (const auto *value = parsed.vector("EmissiveColor1"))
                    out.emissiveColor = {(*value)[0], (*value)[1], (*value)[2]};
            }
            catch (const std::exception &ex)
            {
                run.problem("материал " + name + ": " + ex.what());
            }
            scene.materials.push_back(std::move(out));
            return run.shared.materials.emplace(resource.entry, scene.materials.size() - 1).first->second;
        }

        // color — текстура нужна как цвет или свечение (а не как карта нормалей или блеска)
        std::optional<std::size_t> texture(const Run &run, std::size_t materialIndex, const std::string &name, bool color)
        {
            const auto found = run.model.child(materialIndex, assets::AssetKind::Texture, name);
            if (!found)
                return std::nullopt;
            return texture(run.shared, run.model.assets[*found].resource, name, color, run.prefix);
        }

        // текстура из ресурса пакета: на видеокарту уходит один раз, сколько бы материалов её ни звали
        std::optional<std::size_t> texture(Shared &shared, const upak::FoundResource &resource, const std::string &name,
                                           bool color, const std::string &prefix)
        {
            auto &scene = shared.scene;
            if (const auto it = shared.textures.find(resource.entry); it != shared.textures.end())
            {
                if (it->second && color)
                    scene.textures[*it->second].color = true;
                return it->second;
            }

            std::optional<std::size_t> out;
            try
            {
                scene.textures.push_back(
                    {name, GpuTexture{resource.data(), compressedTextures_}, resource.package, std::nullopt, color});
                out = scene.textures.size() - 1;
            }
            catch (const std::exception &ex)
            {
                scene.problems.push_back(prefix + "текстура " + name + ": " + ex.what());
            }
            return shared.textures.emplace(resource.entry, out).first->second;
        }

        // Клипы модели. Ищутся отдельным запросом: если пакет с анимациями не читается,
        // модель всё равно показывается, а в проблемах появляется причина.
        void addClips(ModelScene &scene, const catalog::Entry &entry)
        {
            try
            {
                const auto model = query_.select(entry, assets::Select::Animations);
                // ненайденных клипов бывают сотни (потоковые и без файла) — в проблемы идёт одно число
                if (!model.missing.empty())
                    scene.problems.push_back("не найдено анимаций: " + std::to_string(model.missing.size()));
                for (const auto &asset : model.assets)
                {
                    if (asset.kind != assets::AssetKind::Animation)
                        continue;
                    const auto bytes = asset.resource.data();
                    FileReader r{bytes};
                    scene.clips.push_back({asset.name, asset.via, anim::ClipHeader{r}, {bytes.begin(), bytes.end()}});
                }
                std::ranges::sort(scene.clips, {}, &SceneClip::name);
            }
            catch (const std::exception &ex)
            {
                scene.clips.clear();
                scene.problems.push_back(std::string("анимации не загружены: ") + ex.what());
            }
        }

        upak::Media &media_;
        assets::AssetQuery query_;
        assets::PlacedQuery placed_; // после query_: держит на него ссылку
        assets::GroundQuery groundQuery_;
        world::RoomObjects *objects_ = nullptr;
        const world::RoomGround *ground_ = nullptr;
        bool compressedTextures_ = true;
    };
} // namespace viewer
