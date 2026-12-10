#include "app.hpp"
#include "catalog.hpp"
#include "catalog_check.hpp"
#include "console_report.hpp"
#include "data_paths.hpp"

#include <cstdio>
#include <exception>
#include <print>
#include <string_view>

namespace
{
    const DataPaths kPaths{
        .scripts = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/scripts.obsp",
        .manifest = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/manifest.bin",
        .media = "/Users/xotamxudoyberganov/dev/cpp/d2_asset_parser_cpp/extracting_files/media.upak",
        .exportDir = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/build/export",
    };
    constexpr std::string_view kStartModel = "Death";
} // namespace

// ds2parser                  вьювер, сразу открыта модель kStartModel
// ds2parser Despair          вьювер, сразу открыта названная модель
// ds2parser --report         отчёт в консоль: файлы, каталог, запросы
// ds2parser --export Death   модель в файл .glb в папке exportDir
// ds2parser --check          прогон всего каталога; код возврата 1, если что-то не разобралось
int main(int argc, char **argv)
try
{
    const std::string_view first = argc > 1 ? argv[1] : "";
    const std::string_view second = argc > 2 ? argv[2] : kStartModel;

    if (first == "--report")
        report::printAll(kPaths, second);
    else if (first == "--check")
        return report::checkCatalog(kPaths) == 0 ? 0 : 1;
    else if (first == "--export")
        report::exportModel(catalog::Catalog{kPaths.scripts, kPaths.manifest}, kPaths, second);
    else
        viewer::App{kPaths}.run(first.empty() ? kStartModel : first);
    return 0;
}
catch (const std::exception &e)
{
    std::println(stderr, "Ошибка: {}", e.what());
    return 2;
}
