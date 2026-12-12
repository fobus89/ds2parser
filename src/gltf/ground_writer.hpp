#pragma once

#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "glb_writer.hpp"
#include "ground_query.hpp"
#include "media.hpp"
#include "patch_mesh.hpp"

namespace gltf
{
    // сколько земли записано в файл
    struct GroundCounts
    {
        std::size_t patches = 0;
        std::size_t vertices = 0;
        std::size_t triangles = 0;
    };

    // Записывает землю в .glb: кусок — один меш и один узел, материал куска — один его primitive.
    // Оси и обход треугольников переводятся так же, как у мешей модели: (x, y, z) → (−x, z, y).
    // picture(ресурс, имя) кладёт текстуру в файл и возвращает её номер (у экспортёра там же отсев повторов).
    inline GroundCounts writeGround(
        GlbWriter &glb, const assets::Ground &ground,
        const std::function<std::optional<std::size_t>(const upak::FoundResource &, const std::string &)> &picture)
    {
        // материал земли → материал glTF; пишется при первом куске, которому он нужен:
        // материал, который нигде не оказался главным, в файл не попадает
        std::vector<std::optional<std::size_t>> materials(ground.materials.size());
        const auto material = [&](std::size_t index) {
            if (!materials[index])
            {
                MaterialInfo info;
                info.name = ground.materials[index].description.name;
                if (ground.materials[index].diffuse)
                    info.baseColorTexture = picture(*ground.materials[index].diffuse, ground.materials[index].description.diffuse);
                materials[index] = glb.addMaterial(info);
            }
            return *materials[index];
        };

        GroundCounts counts;
        for (const auto &patch : ground.patches)
        {
            const auto &mesh = patch.mesh;
            std::vector<float> positions, normals, texcoords, tangents;
            for (std::size_t i = 0; i < mesh.vertexCount(); ++i)
            {
                const float *v = mesh.vertices.data() + i * terrain::PatchMesh::kVertexFloats;
                positions.insert(positions.end(), {-v[0], v[2], v[1]});
                normals.insert(normals.end(), {-v[3], v[5], v[4]});
                tangents.insert(tangents.end(), {-v[6], v[8], v[7], v[9]});
                texcoords.insert(texcoords.end(), {v[10], v[11]});
            }
            const auto positionAccessor = glb.addFloats(positions, 3, true);
            const auto normalAccessor = glb.addFloats(normals, 3);
            const auto texcoordAccessor = glb.addFloats(texcoords, 2);
            const auto tangentAccessor = glb.addFloats(tangents, 4);

            std::vector<Primitive> primitives;
            for (const auto &range : mesh.ranges)
            {
                std::vector<std::uint16_t> indices(range.indexCount);
                for (std::size_t i = 0; i < range.indexCount; i += 3)
                {
                    indices[i] = mesh.indices[range.indexStart + i];
                    indices[i + 1] = mesh.indices[range.indexStart + i + 2]; // меняем обход
                    indices[i + 2] = mesh.indices[range.indexStart + i + 1];
                }
                primitives.push_back({positionAccessor, normalAccessor, texcoordAccessor, tangentAccessor, std::nullopt,
                                      glb.addIndices(indices), material(patch.materials[range.layer]), std::nullopt});
            }
            glb.addNode(patch.label, glb.addMesh(patch.label, primitives));
            ++counts.patches;
            counts.vertices += mesh.vertexCount();
            counts.triangles += mesh.indices.size() / 3;
        }
        return counts;
    }

    // Земля для плавного смешивания: кусок — один меш с одним primitive (BlendedPatchMesh), в COLOR_0 — веса
    // его материалов. Материал glTF — один на каждый набор материалов куска («земля: Z1_grass + Z1_dirt»):
    // цвет — текстура первого, а все слои с повтором лежат в extras:
    //   {"ds2TerrainLayers":[{"texture":3,"scale":200},{"texture":5,"scale":500}]}
    //   texture — номер текстуры glTF, scale — размер одного повтора в единицах мира (TerrainMaterial::scale).
    // Смешивает слои шейдер (в Unity — DS2/TerrainBlend); Blender и просмотр .glb покажут только первый слой.
    inline GroundCounts writeBlendedGround(
        GlbWriter &glb, const assets::Ground &ground,
        const std::function<std::optional<std::size_t>(const upak::FoundResource &, const std::string &)> &picture)
    {
        std::vector<std::optional<std::optional<std::size_t>>> textures(ground.materials.size()); // материал → текстура
        const auto texture = [&](std::size_t index) {
            if (!textures[index])
                textures[index] = ground.materials[index].diffuse
                                      ? picture(*ground.materials[index].diffuse, ground.materials[index].description.diffuse)
                                      : std::nullopt;
            return *textures[index];
        };
        std::map<std::vector<std::size_t>, std::size_t> materials; // набор материалов куска → материал glTF
        const auto material = [&](const assets::GroundPatch &patch) {
            const std::vector<std::size_t> key(patch.materials.begin(), patch.materials.begin() + patch.layerCount);
            if (const auto found = materials.find(key); found != materials.end())
                return found->second;
            MaterialInfo info;
            info.name = "земля:";
            info.extras = R"({"ds2TerrainLayers":[)";
            for (std::size_t layer = 0; layer < key.size(); ++layer)
            {
                const auto &description = ground.materials[key[layer]].description;
                const auto index = texture(key[layer]);
                info.name += (layer ? " + " : " ") + description.name;
                info.extras += std::format(R"({}{{"texture":{},"scale":{}}})", layer ? "," : "", index ? static_cast<long>(*index) : -1L,
                                           description.scale);
                if (layer == 0)
                    info.baseColorTexture = index;
            }
            info.extras += "]}";
            return materials.emplace(key, glb.addMaterial(info)).first->second;
        };

        GroundCounts counts;
        for (const auto &patch : ground.patches)
        {
            const auto &mesh = patch.blended;
            if (mesh.indices.empty() || patch.layerCount == 0)
                continue;
            std::vector<float> positions, normals, texcoords, tangents, colors;
            for (std::size_t i = 0; i < mesh.vertexCount(); ++i)
            {
                const float *v = mesh.vertices.data() + i * terrain::BlendedPatchMesh::kVertexFloats;
                positions.insert(positions.end(), {-v[0], v[2], v[1]});
                normals.insert(normals.end(), {-v[3], v[5], v[4]});
                tangents.insert(tangents.end(), {-v[6], v[8], v[7], v[9]});
                texcoords.insert(texcoords.end(), {v[10], v[11]});
                colors.insert(colors.end(), {v[12], v[13], v[14], v[15]});
            }
            std::vector<std::uint16_t> indices(mesh.indices.size());
            for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
            {
                indices[i] = mesh.indices[i];
                indices[i + 1] = mesh.indices[i + 2]; // меняем обход
                indices[i + 2] = mesh.indices[i + 1];
            }
            const Primitive primitive{glb.addFloats(positions, 3, true), glb.addFloats(normals, 3), glb.addFloats(texcoords, 2),
                                      glb.addFloats(tangents, 4), glb.addFloats(colors, 4), glb.addIndices(indices),
                                      material(patch), std::nullopt};
            glb.addNode(patch.label, glb.addMesh(patch.label, std::span{&primitive, 1}));
            ++counts.patches;
            counts.vertices += mesh.vertexCount();
            counts.triangles += mesh.indices.size() / 3;
        }
        return counts;
    }
} // namespace gltf
