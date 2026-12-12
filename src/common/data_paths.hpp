#pragma once

#include <filesystem>

// Где лежат файлы игры и куда писать результаты.
//
// В gameData файлы называются как в игре: scripts.obsp, manifest.bin, worlds.bin и архивы .upak.
// Имена архивов нигде в коде не записаны — они берутся из manifest.bin (media → media.upak,
// maps → maps.upak), см. upak::Media.
struct DataPaths
{
    std::filesystem::path gameData;  // папка с файлами игры
    std::filesystem::path exportDir; // папка для выгруженных .glb
    // Апскейлер текстур Real-ESRGAN: папка с программой realesrgan-ncnn-vulkan и её папкой models
    // (скачивает CMake, см. cmake/third_party.cmake). Пусто — апскейлера нет, галочка во вьювере выключена.
    std::filesystem::path upscalerDir;
    std::filesystem::path upscaleCache; // сюда складываются улучшенные текстуры, чтобы не считать их заново

    [[nodiscard]] std::filesystem::path scripts() const { return gameData / "scripts.obsp"; }
    [[nodiscard]] std::filesystem::path manifest() const { return gameData / "manifest.bin"; }
    [[nodiscard]] std::filesystem::path worlds() const { return gameData / "worlds.bin"; }
};
