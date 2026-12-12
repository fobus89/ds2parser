#include "app.hpp"
#include "catalog.hpp"
#include "catalog_check.hpp"
#include "console_report.hpp"
#include "data_paths.hpp"
#include "ground_check.hpp"
#include "placed_check.hpp"
#include "server.hpp"

#include <cstdio>
#include <exception>
#include <print>
#include <string_view>

namespace
{
    // Файлы игры лежат в папке game_data проекта (в git она не попадает).
    const DataPaths kPaths{
        .gameData = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/game_data",
        .exportDir = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/build/export",
        .upscalerDir = DS2_UPSCALER_DIR, // куда CMake скачал Real-ESRGAN
        .upscaleCache = "/Users/xotamxudoyberganov/dev/cpp/ds2parser/build/upscale",
    };
    constexpr std::string_view kStartModel = "Death";
} // namespace

// ds2parser                  вьювер, сразу открыта модель kStartModel
// ds2parser Despair          вьювер, сразу открыта названная модель
// ds2parser --report         отчёт в консоль: файлы, каталог, запросы
// ds2parser --export Death   модель, комната или локация (Z1_Twn) в файл .glb в папке exportDir
// ds2parser --export-region world_z1_ld_rm15   комната вместе с соседними — в один файл
// ds2parser --export-ground world Z1_Ground   вся земля мира одним файлом с весами материалов для смешивания
// ds2parser --mcp            сервер MCP: поиск и выгрузка ресурсов как инструменты для Claude (см. .mcp.json)
// ds2parser --check          прогон всего каталога; код возврата 1, если что-то не разобралось
// ds2parser --check world_z1 то же, но только записи с этим текстом в имени (здесь — комнаты первой зоны)
// ds2parser --check-placed [world_z1_twn]  всё, что расставлено в комнатах: лестницы, двери, предметы
// ds2parser --check-ground [world_z1_os]   земля под комнатами: куски плиток ландшафта
int main(int argc, char **argv)
try
{
    const std::string_view first = argc > 1 ? argv[1] : "";
    const std::string_view second = argc > 2 ? argv[2] : kStartModel;

    if (first == "--report")
        report::printAll(kPaths, second);
    else if (first == "--check")
        return report::checkCatalog(kPaths, argc > 2 ? argv[2] : "") == 0 ? 0 : 1;
    else if (first == "--check-placed")
        return report::checkPlaced(kPaths, argc > 2 ? argv[2] : "") == 0 ? 0 : 1;
    else if (first == "--check-ground")
        return report::checkGround(kPaths, argc > 2 ? argv[2] : "") == 0 ? 0 : 1;
    else if (first == "--export" || first == "--export-region")
        report::exportModel(catalog::Catalog{kPaths.scripts(), kPaths.manifest(), kPaths.worlds()}, kPaths, second,
                            first == "--export-region");
    else if (first == "--export-ground")
        report::exportGround(catalog::Catalog{kPaths.scripts(), kPaths.manifest(), kPaths.worlds()}, kPaths,
                             argc > 2 ? argv[2] : "world", argc > 3 ? argv[3] : "Z1_Ground");
    else if (first == "--mcp")
        mcp::Server{kPaths}.run();
    else
        viewer::App{kPaths}.run(first.empty() ? kStartModel : first);
    return 0;
}
catch (const std::exception &e)
{
    std::println(stderr, "Ошибка: {}", e.what());
    return 2;
}
