#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "catalog.hpp"
#include "theme.hpp"

namespace viewer
{
    // Левая панель: поиск и список моделей каталога (целые модели, не их части).
    // В памяти только строки каталога; сама модель грузится, когда её выбрали.
    class ModelListPanel
    {
    public:
        // Рисует панель в прямоугольнике position/size. Возвращает номер модели в cat.entries(),
        // если её выбрали в этом кадре (мышью или стрелками вверх-вниз).
        std::optional<std::size_t> draw(const catalog::Catalog &cat, std::optional<std::size_t> selected,
                                        ImVec2 position, ImVec2 size)
        {
            if (!filtered_)
                filter(cat);

            std::optional<std::size_t> picked;
            ImGui::SetNextWindowPos(position);
            ImGui::SetNextWindowSize(size);
            ImGui::Begin("Модели", nullptr, kPanelFlags);

            ImGui::TextUnformatted("Модели");
            ImGui::SameLine();
            ImGui::TextColored(color::kDim, "%zu из %zu", indices_.size(), cat.entries().size());

            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##search", "Поиск по имени или пакету", search_.data(), search_.size()))
                filter(cat);
            const bool typing = ImGui::IsItemActive();

            // стрелки листают список, пока курсор не в поле поиска
            int step = 0;
            if (!typing && !indices_.empty())
                step = ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);

            ImGui::BeginChild("##list", {0, 0}, ImGuiChildFlags_None);
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(indices_.size()));
            if (step != 0)
            {
                const auto current = std::ranges::find(indices_, selected.value_or(indices_.front()));
                auto row = current == indices_.end() ? 0 : static_cast<int>(current - indices_.begin()) + step;
                row = std::clamp(row, 0, static_cast<int>(indices_.size()) - 1);
                picked = indices_[static_cast<std::size_t>(row)];
                scrollToRow_ = row;
            }
            else if (reveal_)
            {
                if (const auto it = std::ranges::find(indices_, *reveal_); it != indices_.end())
                    scrollToRow_ = static_cast<int>(it - indices_.begin());
                reveal_.reset();
            }
            if (scrollToRow_ >= 0)
                clipper.IncludeItemByIndex(scrollToRow_); // иначе невидимую строку не к чему прокручивать

            auto *draw = ImGui::GetWindowDrawList();
            const auto textColor = ImGui::GetColorU32(ImGuiCol_Text), dimColor = ImGui::GetColorU32(color::kDim);
            while (clipper.Step())
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
                {
                    const auto index = indices_[static_cast<std::size_t>(row)];
                    const auto &entry = cat.entries()[index];
                    const bool isSelected = selected == index || picked == index;

                    ImGui::PushID(static_cast<int>(index));
                    const auto textPosition = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##row", isSelected))
                        picked = index;
                    if (scrollToRow_ == row)
                    {
                        ImGui::SetScrollHereY(0.5f);
                        scrollToRow_ = -1;
                    }

                    // имя — слева, пакет — справа приглушённым цветом; длинное имя обрезается перед пакетом
                    const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
                    const char *package = entry.package ? entry.package->name.c_str() : "";
                    const float packageWidth = ImGui::CalcTextSize(package).x;
                    draw->PushClipRect(lo, {hi.x - packageWidth - 16, hi.y}, true);
                    draw->AddText({textPosition.x + 4, textPosition.y}, textColor, entry.name.c_str());
                    draw->PopClipRect();
                    draw->AddText({hi.x - packageWidth - 6, textPosition.y}, dimColor, package);
                    ImGui::PopID();
                }
            ImGui::EndChild();
            ImGui::End();
            return picked;
        }

        // прокрутить список к модели (когда её выбрали не мышью, а при запуске)
        void reveal(std::size_t index) noexcept { reveal_ = index; }

    private:
        static constexpr ImGuiWindowFlags kPanelFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                                        ImGuiWindowFlags_NoSavedSettings |
                                                        ImGuiWindowFlags_NoBringToFrontOnFocus;

        static std::string lower(std::string_view text)
        {
            std::string out(text);
            for (auto &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        // номера строк каталога, в имени или пакете которых есть текст поиска
        void filter(const catalog::Catalog &cat)
        {
            const auto needle = lower(search_.data());
            indices_.clear();
            for (std::size_t i = 0; i < cat.entries().size(); ++i)
            {
                const auto &entry = cat.entries()[i];
                if (needle.empty() || lower(entry.name).find(needle) != std::string::npos ||
                    (entry.package && entry.package->name.find(needle) != std::string::npos))
                    indices_.push_back(i);
            }
            filtered_ = true;
        }

        std::array<char, 128> search_{};
        std::vector<std::size_t> indices_;
        bool filtered_ = false;
        int scrollToRow_ = -1;
        std::optional<std::size_t> reveal_;
    };
} // namespace viewer
