#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include <imgui.h>

#include "animation_player.hpp"
#include "clip_list.hpp"
#include "model_scene.hpp"
#include "render_options.hpp"
#include "texture_enhancer.hpp"
#include "theme.hpp"

namespace viewer
{
    // Что пользователь попросил в правой панели в этом кадре.
    struct InspectorActions
    {
        bool frame = false;        // показать модель целиком
        bool exportModel = false;  // выгрузить в glTF
        std::optional<std::size_t> clip; // проиграть клип с этим номером в ModelScene::clips
        std::optional<bool> enhance;     // галочку «улучшить текстуры» поставили (true) или сняли (false)
        std::optional<bool> neighbours;  // галочку «с соседними комнатами» поставили или сняли
        std::optional<bool> placed;      // галочку «расставленные предметы» поставили или сняли
        std::optional<bool> ground;      // галочку «земля» поставили или сняли
    };

    // Правая панель: что за модель выбрана, из чего она состоит и что не нашлось.
    // Галочки у частей включают и выключают их в 3D-окне, строка в списке анимаций запускает клип,
    // галочка «Улучшить текстуры» запускает апскейл (TextureEnhancer) и потом переключает вид.
    class InspectorPanel
    {
    public:
        // status — строка под кнопками (например, куда записан экспорт)
        InspectorActions draw(ModelScene *scene, const AnimationPlayer &player, const TextureEnhancer &enhancer,
                              RenderOptions &options, const std::string &status, ImVec2 position, ImVec2 size)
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
            if (entry.kind == catalog::Entry::Kind::Area)
                ImGui::TextColored(color::kDim, "локация %s  ·  комнат %zu из %zu", entry.descriptionClass.c_str(),
                                   scene->neighboursLoaded, entry.attachments.size());
            else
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

            // комната: показать вместе с теми, что игра держит загруженными рядом с ней
            if (scene->neighbours != 0)
            {
                bool together = scene->neighboursLoaded != 0;
                if (ImGui::Checkbox(("С соседними комнатами: " + std::to_string(scene->neighbours)).c_str(), &together))
                    actions.neighbours = together;
            }

            // комната и локация: с лестницами, дверями и предметами из worlds.bin или только стены из пакета
            if (scene->entry && scene->entry->kind != catalog::Entry::Kind::Model)
            {
                bool placed = scene->withPlaced;
                const auto label = placed ? "Расставленные предметы: " + std::to_string(scene->placed)
                                          : std::string("Расставленные предметы");
                if (ImGui::Checkbox((label + "###placed").c_str(), &placed))
                    actions.placed = placed;

                // земля под комнатой: куски плиток ландшафта (у подземелий их нет)
                bool ground = scene->withGround;
                const auto groundLabel = ground ? "Земля: кусков " + std::to_string(scene->groundPatches) : std::string("Земля");
                if (ImGui::Checkbox((groundLabel + "###ground").c_str(), &ground))
                    actions.ground = ground;
            }

            // свет: с картами и без — чтобы сравнить
            ImGui::Checkbox("Карты нормалей", &options.normalMaps);
            ImGui::SameLine();
            ImGui::Checkbox("Блики", &options.specular);

            // галочка стоит и пока идёт работа: снять её — значит прервать
            bool enhanced = scene->enhanced || enhancer.busy();
            ImGui::BeginDisabled(!enhancer.available() || scene->textures.empty());
            if (ImGui::Checkbox("Улучшить текстуры (Real-ESRGAN)", &enhanced))
                actions.enhance = enhanced;
            ImGui::EndDisabled();
            if (!enhancer.status().empty())
            {
                ImGui::PushStyleColor(ImGuiCol_Text, color::kDim);
                ImGui::TextWrapped("%s", enhancer.status().c_str());
                ImGui::PopStyleColor();
            }
            ImGui::Spacing();

            if (!scene->clips.empty() &&
                ImGui::CollapsingHeader(("Анимации: " + std::to_string(scene->clips.size())).c_str(),
                                        ImGuiTreeNodeFlags_DefaultOpen))
                actions.clip = clips_.draw(*scene, player);

            if (ImGui::CollapsingHeader(("Части: " + std::to_string(scene->parts.size())).c_str(),
                                        ImGuiTreeNodeFlags_DefaultOpen))
            {
                // в локации частей тысячи: рисуются только строки, попавшие в окно
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(scene->parts.size()),
                              ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing());
                while (clipper.Step())
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto &part = scene->parts[static_cast<std::size_t>(i)];
                        ImGui::PushID(i);
                        ImGui::Checkbox(part.label.c_str(), &part.visible);
                        ImGui::Indent(30);
                        ImGui::TextColored(color::kDim, "%s%s · %zu треуг. · %s", part.skinned ? "с костями" : "статичная",
                                           part.effect ? ", эффект или тень" : "", part.triangleCount,
                                           part.refNode.empty() ? "без узла" : part.refNode.c_str());
                        ImGui::Unindent(30);
                        ImGui::PopID();
                    }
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
                    const auto &shown = texture.shown(scene->enhanced);
                    ImGui::TextColored(color::kDim, "%u×%u %s%s", shown.width(), shown.height(), shown.format().c_str(),
                                       &shown == &texture.texture ? "" : ", улучшена");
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

        ClipList clips_;
    };
} // namespace viewer
