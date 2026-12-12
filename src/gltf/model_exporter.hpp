#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <span>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "alpha_meaning.hpp"
#include "asset_query.hpp"
#include "bod_document.hpp"
#include "catalog.hpp"
#include "dds_decoder.hpp"
#include "glb_writer.hpp"
#include "ground_query.hpp"
#include "ground_writer.hpp"
#include "helper_shader.hpp"
#include "liquid_surface.hpp"
#include "material.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "name_hash.hpp"
#include "part_placement.hpp"
#include "part_visual.hpp"
#include "placed_query.hpp"
#include "placement.hpp"
#include "png_encoder.hpp"
#include "resource_entry.hpp"
#include "room_ground.hpp"
#include "room_objects.hpp"
#include "vertex_blend.hpp"

namespace gltf
{
    // Что получилось при экспорте.
    struct ExportResult
    {
        std::size_t parts = 0;     // частей мешей (узлов сцены)
        std::size_t meshes = 0;    // мешей в файле: часть, стоящая в сцене много раз, записана один раз
        std::size_t vertices = 0;  // вершин в файле
        std::size_t triangles = 0;
        std::size_t textures = 0;
        std::size_t fileBytes = 0;
        std::vector<std::string> skipped;  // части, не попавшие в файл по настройкам (см. ExportOptions)
        std::vector<std::string> warnings; // что не получилось и почему
    };

    struct ExportOptions
    {
        // Части-эффекты и теневая геометрия: все их материалы — служебные шейдеры (material::isHelperShader).
        // У Смерти это огромные призрачные руки Жнеца: в игре они видны только в облике Жнеца, а в файле
        // висят над моделью. В комнатах Земли — белые копии зданий, которые в игре только отбрасывают тень.
        bool effects = false;

        // Цвета вершин (COLOR_0). Смысл у них зависит от шейдера: небо и облака (diff_scroll_cloudmask2) берут
        // из них оттенок и прозрачность краёв, а у камней кузни там белый цвет с нулевой альфой. Поэтому
        // пишутся только по просьбе — для неба зоны (exportPlaced "world_z1_sky").
        // Байты цвета в вершине лежат как B, G, R, A (D3DCOLOR) — порядок по смыслу не проверен: у неба
        // купол тогда голубовато-серый (140, 148, 155), а с R, G, B, A был бы тёплым (155, 148, 140).
        bool vertexColors = false;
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
    //   карты нормалей: зелёный канал переворачивается (в игре он смотрит вниз по картинке, в glTF — вверх).
    //
    // Модель выгружается в позе покоя скелета (assets::PartPlacement). Сам скелет и веса в файл не пишутся.
    //   Части с костями пересчитаны через кости: у каждой свой меш.
    //   Статичные части записаны как в игре, в координатах своего узла, а место задаёт матрица узла сцены.
    //   Поэтому часть, стоящая много раз (дерево в комнате), лежит в файле одним мешем, а узлов у неё много —
    //   Blender открывает их как связанные копии. Текстура и материал тоже пишутся по одному разу.
    class ModelExporter
    {
    public:
        // objects — что расставлено в комнатах, ground — какие плитки земли у комнат (оба из worlds.bin);
        // nullptr — комнаты выгружаются без этого
        ModelExporter(const catalog::Catalog &cat, upak::Media &media, world::RoomObjects *objects = nullptr,
                      const world::RoomGround *ground = nullptr)
            : cat_{cat}, query_{cat, media}, placed_{cat, query_}, groundQuery_{cat, media}, objects_{objects}, ground_{ground}
        {
        }

        // модель по имени из каталога (точное совпадение — первым)
        ExportResult exportModel(std::string_view modelName, const std::filesystem::path &path,
                                 const ExportOptions &options = {})
        {
            const auto found = cat_.search(modelName);
            if (found.empty())
                throw std::runtime_error("glTF: модель " + std::string(modelName) + " не найдена");
            return exportModel(*found.front(), path, options);
        }

        // entry — что выгрузить; neighbours — соседние комнаты, которые записать в тот же файл
        ExportResult exportModel(const catalog::Entry &entry, const std::filesystem::path &path,
                                 const ExportOptions &options = {},
                                 std::span<const catalog::Entry *const> neighbours = {})
        {
            Shared shared{options, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
            addModel(shared, entry, "");
            for (const auto *neighbour : neighbours)
            {
                try
                {
                    addModel(shared, *neighbour, neighbour->name + ": ");
                }
                catch (const std::exception &ex) // сосед не прочитался — остальное всё равно выгружается
                {
                    shared.result.warnings.push_back(neighbour->name + ": " + ex.what());
                }
            }
            if (objects_)
                for (const auto &room : entry.objectRooms) // регионы локации без своей геометрии
                    addPlaced(shared, room, room + ": ");
            if (ground_)
                addGround(shared);
            shared.result.textures = shared.glb.textureCount();
            shared.result.fileBytes = shared.glb.write(path, entry.name);
            return std::move(shared.result);
        }

        // Только расставленное в регионе — для регионов без своей комнаты, например неба зоны: "world_z1_sky".
        // Нужен objects в конструкторе. name — имя корневого узла.
        ExportResult exportPlaced(std::string_view region, const std::filesystem::path &path, std::string_view name,
                                  const ExportOptions &options = {})
        {
            if (!objects_)
                throw std::runtime_error("glTF: для расставленного нужен world::RoomObjects");
            Shared shared{options, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
            addPlaced(shared, region, "");
            shared.result.textures = shared.glb.textureCount();
            shared.result.fileBytes = shared.glb.write(path, name);
            return std::move(shared.result);
        }

        // Земля мира world одним файлом для плавного смешивания материалов (writeBlendedGround): все куски
        // плиток tiles, без комнат и расставленного. Так землю зоны кладут в сцену один раз, а в кусках
        // локаций её выключают — повторов нет. name — имя корневого узла ("Z1_Ground").
        ExportResult exportGround(std::string_view world, std::span<const std::array<std::int32_t, 2>> tiles,
                                  const std::filesystem::path &path, std::string_view name)
        {
            Shared shared{{}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
            assets::Bounds everywhere;
            everywhere.add(math3d::Vec3{-kEverywhere, -kEverywhere, -kEverywhere});
            everywhere.add(math3d::Vec3{kEverywhere, kEverywhere, kEverywhere});
            const auto ground = groundQuery_.select(world, tiles, everywhere);
            for (const auto &missing : ground.missing)
                shared.result.warnings.push_back("не найдено: " + missing);
            const auto counts = writeBlendedGround(shared.glb, ground, [&](const upak::FoundResource &resource, const std::string &label) {
                return picture(shared, resource.entry, resource.data(), label, false, "").index;
            });
            shared.result.parts = shared.result.meshes = counts.patches;
            shared.result.vertices = counts.vertices;
            shared.result.triangles = counts.triangles;
            shared.result.textures = shared.glb.textureCount();
            shared.result.fileBytes = shared.glb.write(path, name);
            return std::move(shared.result);
        }

    private:
        static constexpr float kEverywhere = 1e9f; // коробка «весь мир» для exportGround

        struct Texture
        {
            std::optional<std::size_t> index; // номер текстуры glTF
            bool hasAlpha = false;
        };

        // картинка, уже записанная в файл: её байты в пакете (DDS) — чтобы узнать копию из другого пакета
        struct Picture
        {
            std::span<const unsigned char> bytes;
            bool asNormal = false;
            Texture texture;
        };

        // общее на весь файл: что уже записано (ключ — ресурс пакета), поэтому ничего не пишется дважды
        struct Shared
        {
            ExportOptions options;
            GlbWriter glb;
            ExportResult result;
            std::unordered_map<const upak::ResourceEntry *, std::size_t> materials;                     // → материал glTF
            std::map<std::pair<const upak::ResourceEntry *, bool>, Texture> textures;                   // ресурс и «это карта нормалей»
            std::map<std::pair<const upak::ResourceEntry *, std::uint32_t>, std::size_t> staticMeshes;  // ресурс и часть → меш glTF
            std::unordered_multimap<std::uint64_t, Picture> pictures;                                   // хеш содержимого DDS → картинка
            std::map<std::string, std::unique_ptr<assets::ModelAssets>> prototypes; // расставленные предметы; пусто — без геометрии
            // для земли: коробка геометрии комнат (без расставленного), их мир и плитки
            assets::Bounds roomBounds;
            std::string world;
            std::vector<std::array<std::int32_t, 2>> tiles;
        };

        // одна запись каталога, которая сейчас пишется в файл
        struct Run
        {
            Shared &shared;
            const assets::ModelAssets &model;
            assets::ModelSkeleton skeleton;
            std::string prefix; // чем начинать предупреждения (имя соседней комнаты)
            std::string name;   // имя узлов расставленного предмета ("Z1_Stair_B_STR_256x256_A_03"); пусто — по мешу

            void warn(const std::string &text) const { shared.result.warnings.push_back(prefix + text); }
        };

        void addModel(Shared &shared, const catalog::Entry &entry, std::string prefix)
        {
            using assets::Select;
            const auto model = query_.select(entry,
                                             Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures);
            Run run{shared, model, assets::ModelSkeleton{model}, std::move(prefix), {}};
            for (const auto &missing : model.missing)
                run.warn("не найдено: " + missing);
            for (std::size_t i = 0; i < model.assets.size(); ++i)
                if (model.assets[i].kind == assets::AssetKind::Mesh)
                    addMesh(run, i);
            if (entry.kind != catalog::Entry::Kind::Room)
                return;
            if (ground_)
                noteGround(shared, entry, run);
            if (objects_)
                addPlaced(shared, entry.name, run.prefix);
        }

        // запомнить для земли: где стоит комната и какие плитки ей нужны
        void noteGround(Shared &shared, const catalog::Entry &room, const Run &run) const
        {
            const auto *ground = ground_->of(room.name);
            if (!ground || ground->tiles.empty() || (!shared.world.empty() && shared.world != ground->world))
                return; // у комнаты нет земли (подземелье) или она из другого мира, чем уже записанные
            shared.world = ground->world;
            for (const auto &tile : ground->tiles)
                if (std::ranges::find(shared.tiles, tile) == shared.tiles.end())
                    shared.tiles.push_back(tile);
            shared.roomBounds.add(assets::modelBounds(run.model, run.skeleton));
        }

        // земля под записанными комнатами: куски плиток ландшафта (см. writeGround)
        void addGround(Shared &shared)
        {
            const auto ground = groundQuery_.select(shared.world, shared.tiles, shared.roomBounds);
            for (const auto &missing : ground.missing)
                shared.result.warnings.push_back("не найдено: " + missing);
            const auto counts = writeGround(shared.glb, ground, [&](const upak::FoundResource &resource, const std::string &name) {
                return picture(shared, resource.entry, resource.data(), name, false, "").index;
            });
            shared.result.parts += counts.patches;
            shared.result.meshes += counts.patches;
            shared.result.vertices += counts.vertices;
            shared.result.triangles += counts.triangles;
        }

        // всё, что расставлено в комнате (лестницы, двери, предметы): геометрия одна, узлов — по числу мест
        void addPlaced(Shared &shared, std::string_view room, const std::string &prefix)
        {
            for (const auto &placement : objects_->of(room))
            {
                const auto *model = prototype(shared, placement, prefix);
                if (!model)
                    continue;
                Run run{shared, *model, assets::ModelSkeleton{*model}.placedAt(placement.matrix),
                        prefix + placement.name + ": ", placement.name};
                for (std::size_t i = 0; i < model->assets.size(); ++i)
                    if (model->assets[i].kind == assets::AssetKind::Mesh)
                        addMesh(run, i);
            }
        }

        // Ресурсы расставленного предмета (читаются один раз на файл); nullptr — выгружать нечего.
        const assets::ModelAssets *prototype(Shared &shared, const world::Placement &placement, const std::string &prefix)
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
                    shared.result.warnings.push_back(prefix + "не найдено: " + missing);
                if (model.count(assets::AssetKind::Mesh) != 0)
                    slot->second = std::make_unique<assets::ModelAssets>(std::move(model));
            }
            catch (const std::exception &ex)
            {
                shared.result.warnings.push_back(prefix + placement.name + ": " + ex.what());
            }
            return slot->second.get();
        }

        void addMesh(Run &run, std::size_t meshIndex)
        {
            const auto &asset = run.model.assets[meshIndex];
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
                const auto label = (run.name.empty() ? asset.via : run.name) + " #" + std::to_string(visual.meshId) +
                                   (visual.refNode.empty() ? "" : " (" + visual.refNode + ")");
                if (visual.meshId >= parsed.parts.size())
                {
                    run.warn(label + ": в меше нет такой части");
                    continue;
                }
                addPart(run, meshIndex, visual, parsed.parts[visual.meshId], label);
            }
        }

        void addPart(Run &run, std::size_t meshIndex, const assets::PartVisual &visual, const mesh::Part &part,
                     const std::string &label)
        {
            const auto meshId = visual.meshId;
            if (part.vertexCount == 0 || part.indexCount == 0)
                return;
            if (!run.shared.options.effects && isEffect(run, meshIndex, part))
            {
                run.shared.result.skipped.push_back(label + " — эффект или тень");
                return;
            }

            const assets::PartPlacement placement{part, run.skeleton, visual.description, visual.refNode};
            if (!placement.problem().empty())
                run.warn(label + ": " + placement.problem());

            if (part.kind == mesh::Part::Kind::Static)
            {
                // геометрия — один раз, место — матрицей узла
                const auto *resource = run.model.assets[meshIndex].resource.entry;
                const auto [slot, isNew] = run.shared.staticMeshes.try_emplace({resource, meshId});
                if (isNew)
                {
                    const auto mesh = writeMesh(run, meshIndex, part, label, nullptr);
                    if (!mesh)
                    {
                        run.shared.staticMeshes.erase(slot);
                        return;
                    }
                    slot->second = *mesh;
                }
                if (placement.matrices().empty())
                    run.shared.glb.addNode(label, slot->second);
                else
                    run.shared.glb.addNode(label, slot->second, toGltf(placement.matrices().front()));
            }
            else if (const auto mesh = writeMesh(run, meshIndex, part, label, &placement))
                run.shared.glb.addNode(label, *mesh);
            else
                return;
            ++run.shared.result.parts;
        }

        // Матрица узла из координат игры в координаты glTF: (x, y, z) → (-x, z, y).
        // Эта перестановка обратна сама себе, поэтому новая матрица = C × M × C.
        [[nodiscard]] static math3d::Mat4 toGltf(const math3d::Mat4 &m) noexcept
        {
            static constexpr math3d::Mat4 kAxes{-1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1};
            return math3d::multiply(kAxes, math3d::multiply(m, kAxes));
        }

        // Записывает геометрию части и возвращает номер меша glTF; nullopt — рисовать нечего.
        // placement задан — вершины ставятся на место (часть с костями в позе покоя);
        // не задан — остаются как в файле (статичная часть в координатах своего узла).
        std::optional<std::size_t> writeMesh(Run &run, std::size_t meshIndex, const mesh::Part &part,
                                             const std::string &label, const assets::PartPlacement *placement)
        {
            // Касательные берутся из меша как есть: они идут вдоль u, как и требует glTF.
            std::vector<float> positions, normals, texcoords, tangents;
            positions.reserve(std::size_t{part.vertexCount} * 3);
            normals.reserve(std::size_t{part.vertexCount} * 3);
            texcoords.reserve(std::size_t{part.vertexCount} * 2);
            tangents.reserve(std::size_t{part.vertexCount} * 4);
            // цвета нужны небу (ExportOptions::vertexColors) и смешиванию двух текстур, вторые UV — только ему
            const bool blends = std::ranges::any_of(part.materials, [&](const auto &range) { return blendsVertices(run, meshIndex, range.name); });
            const bool withColors = run.shared.options.vertexColors || blends;
            std::vector<float> colors, texcoords1;
            if (withColors)
                colors.reserve(std::size_t{part.vertexCount} * 4);
            if (blends)
                texcoords1.reserve(std::size_t{part.vertexCount} * 2);
            bool tangentsValid = true;
            for (std::size_t i = 0; i < part.vertexCount; ++i)
            {
                const auto v = part.vertex(i);
                math3d::Vec3 p{v.position[0], v.position[1], v.position[2]}, n{v.normal[0], v.normal[1], v.normal[2]},
                    t{v.tangent[0], v.tangent[1], v.tangent[2]};
                if (placement)
                    placement->apply(v, p, n, t);
                n = math3d::normalize(n);
                t = math3d::normalize(t);
                positions.insert(positions.end(), {-p.x, p.z, p.y});
                normals.insert(normals.end(), {-n.x, n.z, n.y});
                texcoords.insert(texcoords.end(), {v.uv0[0], 1.0f + v.uv0[1]});
                tangents.insert(tangents.end(), {-t.x, t.z, t.y, v.tangent[3]});
                if (blends)
                    texcoords1.insert(texcoords1.end(), {v.uv1[0], 1.0f + v.uv1[1]});
                if (withColors)
                {
                    const auto channel = [&](int byte) { return static_cast<float>((v.color >> (8 * byte)) & 0xFF) / 255.0f; };
                    colors.insert(colors.end(), {channel(2), channel(1), channel(0), channel(3)});
                }
                tangentsValid = tangentsValid && (v.tangent[3] == 1.0f || v.tangent[3] == -1.0f) &&
                                math3d::length(t) > 0.5f && math3d::length(n) > 0.5f;
            }

            // сначала куски: если ни одного годного нет, вершины в файл не пишутся
            struct Piece
            {
                std::vector<std::uint16_t> indices;
                std::optional<std::size_t> material;
                bool blends = false; // смешивание двух текстур: куску нужны цвета и вторые UV
            };
            std::vector<Piece> pieces;
            for (const auto &range : part.materials)
            {
                if (range.indexCount == 0)
                    continue;
                if (std::uint64_t{range.indexStart} + range.indexCount > part.indexCount || range.indexCount % 3 != 0)
                {
                    run.warn(label + ": у материала " + range.name + " неверный диапазон индексов");
                    continue;
                }
                if (isGreyPlane(run, meshIndex, range.name))
                    continue; // серая плоскость-заглушка внутри общего меша комнаты
                std::vector<std::uint16_t> indices(range.indexCount);
                for (std::size_t i = 0; i < range.indexCount; i += 3)
                {
                    indices[i] = part.index(range.indexStart + i);
                    indices[i + 1] = part.index(range.indexStart + i + 2); // меняем обход
                    indices[i + 2] = part.index(range.indexStart + i + 1);
                }
                pieces.push_back({std::move(indices), material(run, meshIndex, range.name, label), blendsVertices(run, meshIndex, range.name)});
                run.shared.result.triangles += range.indexCount / 3;
            }
            if (pieces.empty())
                return std::nullopt;

            const auto positionAccessor = run.shared.glb.addFloats(positions, 3, true);
            const auto normalAccessor = run.shared.glb.addFloats(normals, 3);
            const auto texcoordAccessor = run.shared.glb.addFloats(texcoords, 2);
            // касательные пишутся, только если они есть у всех вершин части
            const auto tangentAccessor = tangentsValid ? std::optional{run.shared.glb.addFloats(tangents, 4)} : std::nullopt;
            const auto colorAccessor = colors.empty() ? std::nullopt : std::optional{run.shared.glb.addFloats(colors, 4)};
            const auto texcoord1Accessor = texcoords1.empty() ? std::nullopt : std::optional{run.shared.glb.addFloats(texcoords1, 2)};
            std::vector<Primitive> primitives;
            for (const auto &piece : pieces)
            {
                const bool colored = piece.blends || run.shared.options.vertexColors;
                primitives.push_back({positionAccessor, normalAccessor, texcoordAccessor, tangentAccessor,
                                      colored ? colorAccessor : std::nullopt, run.shared.glb.addIndices(piece.indices),
                                      piece.material, piece.blends ? texcoord1Accessor : std::nullopt});
            }
            ++run.shared.result.meshes;
            run.shared.result.vertices += part.vertexCount;
            return run.shared.glb.addMesh(label, primitives);
        }

        static material::Material parseMaterial(const Run &run, std::size_t index)
        {
            FileReader r{run.model.assets[index].resource.data()};
            return material::Material{obsp::bod::Document::parse(r)};
        }

        // Все материалы части — шейдеры эффектов (vfx_*) или тени. Поверхность воды или лавы — не эффект:
        // у такой части все материалы с шейдером жидкости (material::isLiquidShader), и она выгружается.
        static bool isEffect(const Run &run, std::size_t meshIndex, const mesh::Part &part)
        {
            if (part.materials.empty())
                return false;
            bool liquid = true;
            for (const auto &range : part.materials)
            {
                const auto index = run.model.child(meshIndex, assets::AssetKind::Material, range.name);
                if (!index)
                    return false;
                const auto shader = parseMaterial(run, *index).shader;
                if (!material::isHelperShader(shader))
                    return false;
                liquid = liquid && material::isLiquidShader(shader);
            }
            return !liquid;
        }

        // у материала шейдер смешивания двух текстур по вершинам (material::isVertexBlendShader)
        static bool blendsVertices(const Run &run, std::size_t meshIndex, const std::string &name)
        {
            const auto index = run.model.child(meshIndex, assets::AssetKind::Material, name);
            return index && material::isVertexBlendShader(parseMaterial(run, *index).shader);
        }

        // материал — серая плоскость-заглушка (material::isGreyPlaneTexture)
        static bool isGreyPlane(const Run &run, std::size_t meshIndex, const std::string &name)
        {
            const auto index = run.model.child(meshIndex, assets::AssetKind::Material, name);
            if (!index)
                return false;
            return std::ranges::any_of(parseMaterial(run, *index).textures, [](const auto &texture) {
                return texture.first.starts_with("DiffuseMap") && material::isGreyPlaneTexture(texture.second);
            });
        }

        // материал glTF для материала меша; nullopt — ресурс материала не найден
        std::optional<std::size_t> material(Run &run, std::size_t meshIndex, const std::string &name,
                                            const std::string &label)
        {
            const auto found = run.model.child(meshIndex, assets::AssetKind::Material, name);
            if (!found)
            {
                run.warn(label + ": материал " + name + " не найден");
                return std::nullopt;
            }
            const auto index = *found;
            const auto *resource = run.model.assets[index].resource.entry;
            if (const auto it = run.shared.materials.find(resource); it != run.shared.materials.end())
                return it->second;

            const auto parsed = parseMaterial(run, index);
            MaterialInfo info;
            info.name = name;
            if (material::isLiquidShader(parsed.shader))
                return run.shared.materials.emplace(resource, run.shared.glb.addMaterial(liquid(run, index, parsed, info)))
                    .first->second;
            info.doubleSided = parsed.shader.find("2sided") != std::string::npos;
            const bool blends = material::isVertexBlendShader(parsed.shader);
            std::optional<std::size_t> secondColor, secondNormal;
            for (const auto &[parameter, textureName] : parsed.textures)
            {
                if (blends && (parameter == "DiffuseMap2" || parameter == "NormalMap2"))
                {
                    const bool normal = parameter == "NormalMap2";
                    (normal ? secondNormal : secondColor) = this->texture(run, index, textureName, normal).index;
                    continue;
                }
                auto *slot = parameter.starts_with("DiffuseMap")    ? &info.baseColorTexture
                             : parameter.starts_with("NormalMap")   ? &info.normalTexture
                             : parameter.starts_with("EmissiveMap") ? &info.emissiveTexture
                                                                    : nullptr;
                if (!slot || *slot)
                    continue;
                const auto texture = this->texture(run, index, textureName, slot == &info.normalTexture);
                *slot = texture.index;
                if (slot == &info.baseColorTexture)
                    info.alphaCutout = texture.hasAlpha && material::alphaIsCutout(parsed.shader);
            }
            // вторая текстура смешивания: {"ds2VertexBlend":{"texture":5,"normal":6}} (номер −1 — нет)
            if (blends && secondColor)
                info.extras = std::format(R"({{"ds2VertexBlend":{{"texture":{},"normal":{}}}}})", *secondColor,
                                          secondNormal ? static_cast<long long>(*secondNormal) : -1LL);
            return run.shared.materials.emplace(resource, run.shared.glb.addMaterial(info)).first->second;
        }

        // Материал поверхности воды или лавы (material::LiquidSurface): лава — её картинка и она же свечением,
        // вода — гладкий полупрозрачный цвет без картинки.
        MaterialInfo liquid(Run &run, std::size_t materialIndex, const material::Material &parsed, MaterialInfo info)
        {
            const material::LiquidSurface surface{parsed};
            info.baseColor = surface.color;
            info.alphaBlend = surface.color[3] < 1.0f;
            if (surface.texture)
                info.baseColorTexture = texture(run, materialIndex, *surface.texture, false).index;
            if (surface.glows)
                info.emissiveTexture = info.baseColorTexture;
            else
                info.roughness = 0.05f;
            return info;
        }

        // Текстура glTF для текстуры материала; без номера — не найдена или формат не поддержан.
        // asNormal — это карта нормалей: её зелёный канал переворачивается под уговор glTF.
        Texture texture(Run &run, std::size_t materialIndex, const std::string &name, bool asNormal)
        {
            const auto found = run.model.child(materialIndex, assets::AssetKind::Texture, name);
            if (!found)
                return {};
            const auto &resource = run.model.assets[*found].resource;
            return picture(run.shared, resource.entry, resource.data(), name, asNormal, run.prefix);
        }

        // Картинка из ресурса пакета (DDS) → текстура glTF. В файл она идёт один раз: и когда её зовут
        // несколько материалов, и когда та же картинка скопирована в несколько пакетов
        // (сначала сравниваются хеши содержимого, при совпадении — сами байты).
        Texture picture(Shared &shared, const upak::ResourceEntry *entry, std::span<const unsigned char> bytes,
                        const std::string &name, bool asNormal, const std::string &prefix)
        {
            const std::pair key{entry, asNormal};
            if (const auto it = shared.textures.find(key); it != shared.textures.end())
                return it->second;

            const auto digest = nameHash({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
            const auto [first, last] = shared.pictures.equal_range(digest);
            for (auto it = first; it != last; ++it)
                if (it->second.asNormal == asNormal && std::ranges::equal(it->second.bytes, bytes))
                    return shared.textures.emplace(key, it->second.texture).first->second;

            Texture result;
            try
            {
                auto image = texture::decodeDds(bytes);
                if (asNormal)
                    for (std::size_t i = 1; i < image.rgba.size(); i += 4)
                        image.rgba[i] = static_cast<unsigned char>(255 - image.rgba[i]);
                result.hasAlpha = image.hasAlpha;
                result.index = shared.glb.addTexture(name, texture::encodePng(image));
            }
            catch (const std::exception &ex)
            {
                shared.result.warnings.push_back(prefix + "текстура " + name + ": " + ex.what());
            }
            shared.pictures.emplace(digest, Picture{bytes, asNormal, result});
            return shared.textures.emplace(key, result).first->second;
        }

        const catalog::Catalog &cat_;
        assets::AssetQuery query_;
        assets::PlacedQuery placed_; // после query_: держит на него ссылку
        assets::GroundQuery groundQuery_;
        world::RoomObjects *objects_ = nullptr;
        const world::RoomGround *ground_ = nullptr;
    };
} // namespace gltf
