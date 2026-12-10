#pragma once

#include <filesystem>

// Где лежат файлы игры и куда писать результаты.
struct DataPaths
{
    std::filesystem::path scripts;   // scripts.obsp
    std::filesystem::path manifest;  // manifest.bin
    std::filesystem::path media;     // media.upak
    std::filesystem::path exportDir; // папка для выгруженных .glb
};
