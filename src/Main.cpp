#include "catalog.hpp"
#include "asset_query.hpp"
#include "model_exporter.hpp"
#include "media.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <print>
#include <format>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_set>

// Разметка форматов — в комментариях над структурами:
// scripts.obsp — src/scripts_obsp/*.hpp, manifest.bin — src/manifest/*.hpp.

namespace
{
    constexpr const char *kScriptsPath = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/scripts.obsp";
    constexpr const char *kManifestPath = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/manifest.bin";
    constexpr const char *kMediaPath =
        "/Users/xotamxudoyberganov/dev/cpp/d2_asset_parser_cpp/extracting_files/media.upak";
    constexpr const char *kExportDir = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/build/export";

    void printSummary(const obsp::ScriptsObsp &scripts)
    {
        const auto &h = scripts.header();
        std::println("magic={:?} version={} unknown={} recordCount={} tableOffset={} symbolCount={} maxNameLength={}",
                     h.magicText(), h.version, h.unknown, h.recordCount, h.tableOffset, h.symbolCount, h.maxNameLength);

        const auto classes = std::ranges::count(scripts.records(), obsp::RecordKind::ClassDeclaration,
                                                &obsp::RecordEntry::kind);
        std::println("Имена: {}, записи: {}, классов: {}", scripts.names().size(), scripts.records().size(), classes);
    }

    void printManifestSummary(const manifest::Manifest &m)
    {
        const auto outside = std::ranges::count_if(m.packages(), [](const auto &p)
                                                   { return !p.inArchive(); });
        std::println("manifest: version={} путей={} архивов={} пакетов={} (вне архивов: {}), BOD-хвост с байта {}",
                     m.header().version, m.paths().size(), m.archives().size(), m.packages().size(), outside,
                     m.tailOffset());
    }

    // Для каждой записи scripts.obsp ищем её пакет в manifest.bin
    void printPackageLinks(const obsp::ScriptsObsp &scripts, const manifest::Manifest &m)
    {
        std::size_t found = 0;
        for (const auto &record : scripts.records())
            if (m.findPackage(record.packageId))
                ++found;
        std::println("Записей с найденным пакетом: {} из {}", found, scripts.records().size());
    }

    void printCatalog(const catalog::Catalog &cat)
    {
        const auto &entries = cat.entries();
        const auto fromClasses = std::ranges::count_if(entries, [](const auto &e)
                                                       { return e.classRecord != nullptr; });
        std::println("Каталог: {} моделей ({} через классы, {} описаний без класса), не разобрано: {}",
                     entries.size(), fromClasses, entries.size() - fromClasses, cat.diagnostics().size());
        for (std::size_t i = 0; i < cat.diagnostics().size() && i < 3; ++i)
            std::println("  ! {}", cat.diagnostics()[i]);

        // части (AttachVisuals), которые сами оказались отдельной строкой каталога
        std::unordered_set<std::string> visuals;
        for (const auto &e : entries)
            visuals.insert(e.visual);
        std::unordered_set<std::string> parts, partsAsModels;
        for (const auto &e : entries)
            for (const auto &a : e.attachments)
                if (parts.insert(a).second && visuals.contains(a))
                    partsAsModels.insert(a);
        std::println("Разных частей в AttachVisuals: {}, из них сами являются основным мешем модели: {}",
                     parts.size(), partsAsModels.size());

        std::println("Поиск \"death\":");
        const auto found = cat.search("death");
        for (std::size_t i = 0; i < found.size() && i < 5; ++i)
        {
            const auto &e = *found[i];
            std::string parts_;
            for (const auto &a : e.attachments)
                parts_ += (parts_.empty() ? "" : ", ") + a;
            std::println("  {} [{}] пакет {}: Visual={} части=[{}]", e.name, e.descriptionClass,
                         e.package ? e.package->name : "?", e.visual, parts_);
        }
    }

    // Запрос к ресурсам модели: что выбрано, сколько нашлось, сколько распаковано.
    // Каждый запрос — на свежем Media, чтобы было видно, что читается только нужное.
    void printQuery(const catalog::Catalog &cat, std::string_view name, assets::Select what, std::string_view label)
    {
        upak::Media media{kMediaPath, cat.manifest()};
        assets::AssetQuery query{cat, media};

        const auto t0 = std::chrono::steady_clock::now();
        const auto result = query.select(name, what);
        const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        std::string counts;
        for (const auto kind : {assets::AssetKind::Description, assets::AssetKind::Mesh, assets::AssetKind::Material,
                                assets::AssetKind::Texture, assets::AssetKind::Animation})
            if (const auto n = result.count(kind))
                counts += std::format("{}{} {}", counts.empty() ? "" : ", ", assets::kindName(kind), n);

        std::println("{} [{}]: {} | {:.0f} мс, пакетов открыто {}, распаковано {:.1f} МБ, не найдено связей {}", name,
                     label, counts.empty() ? "пусто" : counts, ms, media.openedCount(),
                     static_cast<double>(media.cachedBytes()) / (1024.0 * 1024.0), result.missing.size());
        for (std::size_t i = 0; i < result.missing.size() && i < 3; ++i)
            std::println("    ! {}", result.missing[i]);
    }

    // Все ресурсы модели построчно (без анимаций — их сотни)
    void printModelAssets(const catalog::Catalog &cat, std::string_view name)
    {
        upak::Media media{kMediaPath, cat.manifest()};
        assets::AssetQuery query{cat, media};
        const auto result = query.select(name, assets::Select::All);
        std::println("Ресурсы модели {}:", name);
        for (const auto &a : result.assets)
            if (a.kind != assets::AssetKind::Animation)
                std::println("  {:<9} {:<24} пакет {:<8} #{:<5} {:>8} байт  ← {}", assets::kindName(a.kind), a.name,
                             a.resource.package->name, a.resource.entry->index, a.resource.entry->size, a.via);
        const auto anims = result.of(assets::AssetKind::Animation);
        std::println("  анимаций: {}{}", anims.size(), anims.empty() ? "" : ", например " + anims.front()->name);
    }

    // Модель → файл .glb в kExportDir; открывается в Blender (File → Import → glTF 2.0)
    void exportModel(const catalog::Catalog &cat, std::string_view name)
    {
        upak::Media media{kMediaPath, cat.manifest()};
        gltf::ModelExporter exporter{cat, media};
        std::filesystem::create_directories(kExportDir);
        const auto path = std::filesystem::path{kExportDir} / (std::string(name) + ".glb");

        const auto t0 = std::chrono::steady_clock::now();
        const auto result = exporter.exportModel(name, path);
        const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        std::println("Экспорт {} → {}", name, path.string());
        std::println("  частей {}, вершин {}, треугольников {}, текстур {}, файл {:.1f} МБ, {:.0f} мс", result.parts,
                     result.vertices, result.triangles, result.textures,
                     static_cast<double>(result.fileBytes) / (1024.0 * 1024.0), ms);
        for (const auto &part : result.skipped)
            std::println("  пропущено: {}", part);
        for (const auto &warning : result.warnings)
            std::println("  ! {}", warning);
    }

    // 4. Данные: по строке на каждую запись (их тысячи)
    [[maybe_unused]] void printDataBlocks(const obsp::ScriptsObsp &scripts)
    {
        for (const auto &record : scripts.records())
        {
            if (record.kind == obsp::RecordKind::ClassDeclaration)
            {
                const auto cls = scripts.classDeclaration(record);
                std::println("Класс {}: родитель={}, имён={}, свойств={}", record.shortName, cls.parentName,
                             cls.symbols.size(), cls.propertyCount);
            }
            else
            {
                const auto doc = scripts.bod(record);
                const auto *root = doc.rootObject();
                std::println("BOD {}: класс={}, свойств={}, ссылок={}", record.shortName,
                             root ? root->className.name : "?", root ? root->properties.size() : 0, doc.refs.size());
            }
        }
    }
} // namespace

int main()
try
{
    const catalog::Catalog cat{kScriptsPath, kManifestPath};
    printSummary(cat.scripts());
    printManifestSummary(cat.manifest());
    printPackageLinks(cat.scripts(), cat.manifest());
    printCatalog(cat);

    printModelAssets(cat, "Death");

    using assets::Select;
    printQuery(cat, "Death", Select::Meshes, "только меши");
    printQuery(cat, "Death", Select::Textures, "только текстуры");
    printQuery(cat, "Death", Select::Animations, "только анимации");
    printQuery(cat, "Death", Select::Meshes | Select::Textures, "меши + текстуры");
    printQuery(cat, "Death", Select::All, "всё");

    exportModel(cat, "Death");

    // printDataBlocks(cat.scripts());

    return 0;
}
catch (const std::exception &e)
{
    std::println(stderr, "Ошибка: {}", e.what());
    return 2;
}
