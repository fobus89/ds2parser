#pragma once

#include <filesystem>
#include <string>

namespace upscale
{
    // Что отдать апскейлеру за один запуск: папка с PNG на входе и папка для результата.
    //
    // Модели из поставки Real-ESRGAN (папка models):
    //   realesrgan-x4plus         33 МБ   фотореалистичные картинки, только ×4 — основная
    //   realesrgan-x4plus-anime    9 МБ   рисованные, только ×4
    //   realesr-animevideov3      1.2 МБ  самая лёгкая и быстрая; есть ×2, ×3 и ×4 (по файлу на масштаб)
    // У моделей x4plus масштаб должен быть 4: с другим программа выдаёт испорченную картинку.
    struct Request
    {
        std::filesystem::path input;  // папка с PNG; берутся все файлы в ней, без подпапок
        std::filesystem::path output; // сюда лягут PNG с теми же именами; папка должна существовать
        std::string model = "realesrgan-x4plus";
        int scale = 4;
    };
} // namespace upscale
