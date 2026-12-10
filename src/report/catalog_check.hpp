#pragma once

#include <chrono>
#include <cstddef>
#include <exception>
#include <map>
#include <print>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "asset_query.hpp"
#include "catalog.hpp"
#include "data_paths.hpp"
#include "dds_header.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "mesh_visuals.hpp"
#include "model_skeleton.hpp"
#include "part_placement.hpp"

namespace report
{
    // Проверка всего каталога: каждая модель проходит тот же путь, что во вьювере, —
    // запрос ресурсов, разбор мешей, расстановка частей по скелету, заголовки текстур.
    // Печатает итог и первые примеры сбоев. Возвращает число сбоев (0 — всё разобралось).
    //
    // «Не найдено» — не сбой: ресурса может не быть в media.upak. Сбой — это исключение:
    // формат не разобрался или данные не сошлись с ожиданием.
    inline std::size_t checkCatalog(const DataPaths &paths)
    {
        using assets::AssetKind;
        using assets::Select;
        using Clock = std::chrono::steady_clock;
        using Key = std::pair<std::string, std::size_t>; // пакет и номер ресурса — чтобы считать каждый один раз

        const auto start = Clock::now();
        const catalog::Catalog cat{paths.scripts, paths.manifest};
        upak::Media media{paths.media, cat.manifest()};
        assets::AssetQuery query{cat, media};

        std::size_t withMesh = 0, parts = 0, vertices = 0, triangles = 0;
        std::size_t staticPlaced = 0, staticLost = 0, skinnedPosed = 0, skinnedBind = 0;
        std::set<Key> meshes, textures;
        std::map<std::string, std::size_t> formats, missing, failures;
        std::vector<std::string> examples;
        const auto fail = [&](const std::string &where, const std::string &what) {
            if (failures[what]++ == 0 && examples.size() < 10)
                examples.push_back(where + ": " + what);
        };

        for (const auto &entry : cat.entries())
        {
            media.releasePackages(); // память не растёт: распакованное живёт одну модель
            try
            {
                const auto model =
                    query.select(entry, Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures);
                for (const auto &text : model.missing)
                    ++missing[text.substr(0, text.find(' '))];
                withMesh += model.count(AssetKind::Mesh) > 0;
                const assets::ModelSkeleton skeleton{model};

                for (std::size_t i = 0; i < model.assets.size(); ++i)
                {
                    const auto &asset = model.assets[i];
                    const Key key{asset.resource.package->name, asset.resource.entry->index};
                    try
                    {
                        if (asset.kind == AssetKind::Texture && textures.insert(key).second)
                        {
                            FileReader r{asset.resource.data()};
                            const texture::DdsHeader header{r};
                            ++formats[header.compressed() ? header.fourCC : "без сжатия"];
                        }
                        if (asset.kind != AssetKind::Mesh)
                            continue;

                        const mesh::Mesh parsed{asset.resource.data()};
                        const bool first = meshes.insert(key).second;
                        const auto descriptions = model.parents(i, AssetKind::Description);
                        for (const auto &visual : assets::meshVisuals(model, i))
                        {
                            if (visual.meshId >= parsed.parts.size())
                            {
                                fail(entry.name, "в меше " + asset.name + " нет части из описания");
                                continue;
                            }
                            const auto &part = parsed.parts[visual.meshId];
                            const assets::PartPlacement placement{
                                part, skeleton, descriptions.empty() ? i : descriptions.front(), visual.refNode};
                            const bool placed = placement.problem().empty();
                            if (part.kind == mesh::Part::Kind::Static)
                                ++(placed ? staticPlaced : staticLost);
                            else
                                ++(placed ? skinnedPosed : skinnedBind);
                        }
                        if (first)
                            for (const auto &part : parsed.parts)
                            {
                                ++parts;
                                vertices += part.vertexCount;
                                triangles += part.triangleCount();
                            }
                    }
                    catch (const std::exception &ex)
                    {
                        fail(entry.name + " / " + asset.name, ex.what());
                    }
                }
            }
            catch (const std::exception &ex)
            {
                fail(entry.name, ex.what());
            }
        }

        const auto list = [](const std::map<std::string, std::size_t> &counts) {
            std::string out;
            for (const auto &[name, count] : counts)
                out += (out.empty() ? "" : ", ") + name + " " + std::to_string(count);
            return out.empty() ? std::string("нет") : out;
        };
        std::size_t failed = 0;
        for (const auto &[what, count] : failures)
            failed += count;

        std::println("Проверка каталога: {} моделей, {:.0f} с", cat.entries().size(),
                     std::chrono::duration<double>(Clock::now() - start).count());
        std::println("  моделей с мешем: {}", withMesh);
        std::println("  мешей: {} (частей {}, вершин {}, треугольников {})", meshes.size(), parts, vertices, triangles);
        std::println("  текстур: {} ({})", textures.size(), list(formats));
        std::println("  статичные части: на месте {}, без узла {}", staticPlaced, staticLost);
        std::println("  части с костями: в позе покоя {}, в позе привязки {}", skinnedPosed, skinnedBind);
        std::println("  не найдено: {}", list(missing));
        std::println("  сбоев: {}", failed);
        for (const auto &example : examples)
            std::println("    ! {}", example);
        return failed;
    }
} // namespace report
