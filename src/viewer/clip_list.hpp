#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "animation_player.hpp"
#include "model_scene.hpp"
#include "theme.hpp"

namespace viewer
{
    // Список клипов анимации выбранной модели с поиском. Рисуется внутри правой панели.
    class ClipList
    {
    public:
        // Возвращает номер клипа в scene.clips, если его выбрали в этом кадре.
        std::optional<std::size_t> draw(const ModelScene &scene, const AnimationPlayer &player)
        {
            if (owner_ != scene.entry)
            {
                owner_ = scene.entry;
                search_.fill(0);
                filter(scene);
            }

            std::optional<std::size_t> picked;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##clipSearch", "Поиск анимации", search_.data(), search_.size()))
                filter(scene);
            if (indices_.size() != scene.clips.size())
                ImGui::TextColored(color::kDim, "найдено %zu", indices_.size());

            const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
            const float height = (std::min)(kVisibleRows, static_cast<float>((std::max)(indices_.size(), std::size_t{1}))) * rowHeight +
                                 ImGui::GetStyle().WindowPadding.y * 2;
            ImGui::BeginChild("##clips", {0, height}, ImGuiChildFlags_Borders);
            auto *draw = ImGui::GetWindowDrawList();
            const auto textColor = ImGui::GetColorU32(ImGuiCol_Text), dimColor = ImGui::GetColorU32(color::kDim);
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(indices_.size()));
            while (clipper.Step())
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
                {
                    const auto index = indices_[static_cast<std::size_t>(row)];
                    const auto &clip = scene.clips[index];
                    ImGui::PushID(static_cast<int>(index));
                    const auto textPosition = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##clip", player.selected() == index))
                        picked = index;

                    // имя — слева, длительность — справа приглушённым цветом
                    std::array<char, 24> text{};
                    std::format_to_n(text.data(), text.size() - 1, "{:.2f} с", clip.header.seconds());
                    const char *seconds = text.data();
                    const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
                    const float secondsWidth = ImGui::CalcTextSize(seconds).x;
                    draw->PushClipRect(lo, {hi.x - secondsWidth - 16, hi.y}, true);
                    draw->AddText({textPosition.x + 4, textPosition.y}, textColor, clip.name.c_str());
                    draw->PopClipRect();
                    draw->AddText({hi.x - secondsWidth - 6, textPosition.y}, dimColor, seconds);
                    ImGui::PopID();
                }
            ImGui::EndChild();
            return picked;
        }

    private:
        static constexpr float kVisibleRows = 12;

        static std::string lower(std::string_view text)
        {
            std::string out(text);
            for (auto &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        // номера клипов, в имени которых есть текст поиска
        void filter(const ModelScene &scene)
        {
            const auto needle = lower(search_.data());
            indices_.clear();
            for (std::size_t i = 0; i < scene.clips.size(); ++i)
                if (needle.empty() || lower(scene.clips[i].name).find(needle) != std::string::npos)
                    indices_.push_back(i);
        }

        const catalog::Entry *owner_ = nullptr; // для какой модели собран список
        std::array<char, 96> search_{};
        std::vector<std::size_t> indices_;
    };
} // namespace viewer
