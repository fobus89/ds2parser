#pragma once

#include <array>
#include <filesystem>

#include <imgui.h>

namespace viewer
{
    // Цвета, которыми панели рисуют текст поверх темы.
    namespace color
    {
        inline constexpr ImVec4 kAccent{0.62f, 0.50f, 1.00f, 1.00f}; // фиолетовый — выбранное и важное
        inline constexpr ImVec4 kDim{0.56f, 0.58f, 0.64f, 1.00f};    // второстепенный текст
        inline constexpr ImVec4 kWarning{0.98f, 0.72f, 0.36f, 1.00f};
    } // namespace color

    // Шрифт с русскими буквами берётся из системы: у встроенного шрифта ImGui их нет.
    // Берётся первый существующий файл; false — ни одного нет, остался встроенный шрифт.
    inline bool loadSystemFont(float size)
    {
        static constexpr std::array kCandidates{
            "/System/Library/Fonts/Supplemental/Arial.ttf",                    // macOS
            "/Library/Fonts/Arial.ttf",
            "C:/Windows/Fonts/segoeui.ttf",                                    // Windows
            "C:/Windows/Fonts/arial.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",                 // Linux
            "/usr/share/fonts/TTF/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        };
        auto &io = ImGui::GetIO();
        for (const char *path : kCandidates)
        {
            std::error_code ignored;
            if (std::filesystem::exists(path, ignored) && io.Fonts->AddFontFromFileTTF(path, size))
                return true;
        }
        io.Fonts->AddFontDefault();
        return false;
    }

    // Тёмная тема: скруглённые углы, спокойные серо-синие панели, фиолетовый акцент.
    inline void applyTheme()
    {
        ImGui::StyleColorsDark();
        auto &style = ImGui::GetStyle();
        style.WindowRounding = 0;
        style.ChildRounding = 8;
        style.FrameRounding = 6;
        style.GrabRounding = 6;
        style.PopupRounding = 6;
        style.ScrollbarRounding = 8;
        style.WindowBorderSize = 0;
        style.FrameBorderSize = 0;
        style.WindowPadding = {14, 12};
        style.FramePadding = {10, 6};
        style.ItemSpacing = {8, 7};
        style.ScrollbarSize = 11;

        const auto rgb = [](int r, int g, int b, float a = 1.0f) {
            return ImVec4{static_cast<float>(r) / 255, static_cast<float>(g) / 255, static_cast<float>(b) / 255, a};
        };
        auto *colors = style.Colors;
        colors[ImGuiCol_WindowBg] = rgb(24, 25, 31);
        colors[ImGuiCol_ChildBg] = rgb(30, 32, 40);
        colors[ImGuiCol_PopupBg] = rgb(30, 32, 40);
        colors[ImGuiCol_Text] = rgb(226, 228, 235);
        colors[ImGuiCol_TextDisabled] = rgb(126, 130, 144);
        colors[ImGuiCol_FrameBg] = rgb(38, 41, 52);
        colors[ImGuiCol_FrameBgHovered] = rgb(48, 51, 66);
        colors[ImGuiCol_FrameBgActive] = rgb(56, 59, 78);
        colors[ImGuiCol_Header] = rgb(98, 78, 176, 0.55f);
        colors[ImGuiCol_HeaderHovered] = rgb(98, 78, 176, 0.35f);
        colors[ImGuiCol_HeaderActive] = rgb(98, 78, 176, 0.75f);
        colors[ImGuiCol_Button] = rgb(98, 78, 176, 0.70f);
        colors[ImGuiCol_ButtonHovered] = rgb(116, 94, 204);
        colors[ImGuiCol_ButtonActive] = rgb(86, 68, 160);
        colors[ImGuiCol_CheckMark] = rgb(178, 156, 255);
        colors[ImGuiCol_SliderGrab] = rgb(140, 116, 236);
        colors[ImGuiCol_Separator] = rgb(46, 49, 62);
        colors[ImGuiCol_ScrollbarBg] = rgb(0, 0, 0, 0);
        colors[ImGuiCol_ScrollbarGrab] = rgb(62, 66, 84);
        colors[ImGuiCol_ScrollbarGrabHovered] = rgb(78, 83, 106);
        colors[ImGuiCol_ScrollbarGrabActive] = rgb(98, 78, 176);
    }
} // namespace viewer
