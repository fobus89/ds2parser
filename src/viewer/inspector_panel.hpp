#pragma once

#include <cstddef>
#include <string>

#include <imgui.h>

#include "model_scene.hpp"
#include "theme.hpp"

namespace viewer
{
    // Что пользователь попросил в правой панели в этом кадре.
    struct InspectorActions
    {
        bool frame = false;        // показать модель целиком
        bool exportModel = false;  // выгрузить в glTF
    };

    // Правая панель: что за модель выбрана, из чего она состоит и что не нашлось.
    // Галочки у частей включают и выключают их в 3D-окне.
    class InspectorPanel
    {
    public:
        // status — строка под кнопками (например, куда записан экспорт)
        InspectorActions draw(ModelScene *scene, const std::string &status, ImVec2 position, ImVec2 size)
        {
            InspectorActions actions;
            ImGui::SetNextWindowPos(position);
            ImGui::SetNextWindowSize(size);
            ImGui::Begin("Свойства", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus);
            if (!scene || !scene->entry)
            {
                ImGui::TextColored(color::kDim, "Выбери модель в списке слева");
                ImGui::End();
                return actions;
            }

            const auto &entry = *scene->entry;
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.45f);
            ImGui::TextColored(color::kAccent, "%s", entry.name.c_str());
            ImGui::PopFont();
            ImGui::TextColored(color::kDim, "%s  ·  пакет %s", entry.descriptionClass.c_str(),
                               entry.package ? entry.package->name.c_str() : "?");
            ImGui::Spacing();

            std::size_t vertices = 0, triangles = 0;
            for (const auto &part : scene->parts)
                if (part.visible)
                {
                    vertices += part.vertexCount;
                    triangles += part.triangleCount;
                }
            row("Вершин", vertices);
            row("Треугольников", triangles);
            row("Текстур на видеокарте", scene->textures.size());
            ImGui::TextColored(color::kDim, "Загрузка %.0f мс: пакетов %zu, распаковано %.1f МБ", scene->loadMs,
                               scene->packagesOpened, static_cast<double>(scene->unpackedBytes) / (1024.0 * 1024.0));
            ImGui::Spacing();

            if (ImGui::Button("Показать целиком"))
                actions.frame = true;
            ImGui::SameLine();
            if (ImGui::Button("Экспорт в glTF"))
                actions.exportModel = true;
            if (!status.empty())
                ImGui::TextWrapped("%s", status.c_str());
            ImGui::Spacing();

            if (ImGui::CollapsingHeader(("Части: " + std::to_string(scene->parts.size())).c_str(),
                                        ImGuiTreeNodeFlags_DefaultOpen))
                for (std::size_t i = 0; i < scene->parts.size(); ++i)
                {
                    auto &part = scene->parts[i];
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::Checkbox(part.label.c_str(), &part.visible);
                    ImGui::Indent(30);
                    ImGui::TextColored(color::kDim, "%s%s · %zu треуг. · %s", part.skinned ? "с костями" : "статичная",
                                       part.effect ? ", эффект" : "", part.triangleCount,
                                       part.refNode.empty() ? "без узла" : part.refNode.c_str());
                    ImGui::Unindent(30);
                    ImGui::PopID();
                }

            if (ImGui::CollapsingHeader(("Материалы: " + std::to_string(scene->materials.size())).c_str()))
                for (const auto &material : scene->materials)
                {
                    ImGui::TextUnformatted(material.name.c_str());
                    ImGui::Indent(14);
                    ImGui::TextColored(color::kDim, "шейдер %s", material.shader.c_str());
                    for (const auto &[parameter, name] : material.textureNames)
                        ImGui::TextColored(color::kDim, "%s: %s", parameter.c_str(), name.c_str());
                    ImGui::Unindent(14);
                }

            if (ImGui::CollapsingHeader(("Текстуры на видеокарте: " + std::to_string(scene->textures.size())).c_str()))
                for (const auto &texture : scene->textures)
                {
                    ImGui::TextUnformatted(texture.name.c_str());
                    ImGui::SameLine();
                    ImGui::TextColored(color::kDim, "%u×%u %s", texture.texture.width(), texture.texture.height(),
                                       texture.texture.format().c_str());
                }

            if (!scene->problems.empty() &&
                ImGui::CollapsingHeader(("Проблемы: " + std::to_string(scene->problems.size())).c_str(),
                                        ImGuiTreeNodeFlags_DefaultOpen))
                for (const auto &problem : scene->problems)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, color::kWarning);
                    ImGui::TextWrapped("%s", problem.c_str());
                    ImGui::PopStyleColor();
                }

            ImGui::End();
            return actions;
        }

    private:
        static void row(const char *label, std::size_t value)
        {
            ImGui::TextColored(color::kDim, "%s", label);
            ImGui::SameLine(190);
            ImGui::Text("%zu", value);
        }
    };
} // namespace viewer
