#include "catalog/catalog.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <print>
#include <string>
#include <unordered_set>

// Разметка форматов — в комментариях над структурами:
// scripts.obsp — src/scripts_obsp/*.hpp, manifest.bin — src/manifest/*.hpp.

namespace
{
constexpr const char *kScriptsPath = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/scripts.obsp";
constexpr const char *kManifestPath = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/manifest.bin";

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
    const auto outside = std::ranges::count_if(m.packages(), [](const auto &p) { return !p.inArchive(); });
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
    const auto fromClasses = std::ranges::count_if(entries, [](const auto &e) { return e.classRecord != nullptr; });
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

    // printDataBlocks(cat.scripts());

    return 0;
}
catch (const std::exception &e)
{
    std::println(stderr, "Ошибка: {}", e.what());
    return 2;
}
