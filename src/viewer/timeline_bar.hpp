#pragma once

#include <imgui.h>

#include "animation_player.hpp"
#include "model_scene.hpp"
#include "theme.hpp"

namespace viewer
{
    // Полоса проигрывания под 3D-окном: пуск и пауза, ползунок кадров, повтор и скорость.
    // Показывается, когда у модели есть анимации.
    class TimelineBar
    {
    public:
        static constexpr float kHeight = 74;

        void draw(ModelScene &scene, AnimationPlayer &player, ImVec2 position, ImVec2 size) const
        {
            ImGui::SetNextWindowPos(position);
            ImGui::SetNextWindowSize(size);
            ImGui::SetNextWindowBgAlpha(0.88f);
            ImGui::Begin("Проигрывание", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);

            const auto *clip = player.clip();
            if (!clip)
            {
                if (!player.error().empty())
                    ImGui::TextColored(color::kWarning, "Клип не разобран: %s", player.error().c_str());
                else
                    ImGui::TextColored(color::kDim, "Анимаций: %zu. Выбери клип в списке справа.", scene.clips.size());
                ImGui::End();
                return;
            }

            const float fps = static_cast<float>(clip->header.fps);
            ImGui::TextColored(color::kAccent, "%s", clip->name.c_str());
            ImGui::SameLine();
            ImGui::TextColored(color::kDim, "  %.2f из %.2f с  ·  %u к/с  ·  костей в движении %zu из %zu",
                               static_cast<double>(player.frame() / fps), static_cast<double>(clip->lastFrame() / fps),
                               static_cast<unsigned>(clip->header.fps), player.boundTracks(), clip->tracks.size());

            if (ImGui::Button(player.playing ? "Пауза" : "Пуск", {70, 0}))
                toggle(scene, player);
            ImGui::SameLine();

            // справа от ползунка: повтор, скорость, сброс
            const float tail = 96 + 120 + 120 + ImGui::GetStyle().ItemSpacing.x * 3;
            ImGui::SetNextItemWidth((std::max)(80.0f, ImGui::GetContentRegionAvail().x - tail));
            float frame = player.frame();
            if (ImGui::SliderFloat("##frame", &frame, 0, clip->lastFrame(), "кадр %.0f"))
            {
                player.playing = false; // тянем ползунок — смотрим кадр
                player.seek(scene, frame);
            }
            ImGui::SameLine();
            ImGui::Checkbox("По кругу", &player.loop);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120);
            ImGui::SliderFloat("##speed", &player.speed, 0.1f, 2.0f, "скорость %.1f");
            ImGui::SameLine();
            if (ImGui::Button("Поза покоя", {120, 0}))
                player.stop(scene);
            ImGui::End();
        }

        // пуск или пауза; с конца клипа пуск начинает сначала
        static void toggle(ModelScene &scene, AnimationPlayer &player)
        {
            const auto *clip = player.clip();
            if (!clip)
                return;
            if (!player.playing && player.frame() >= clip->lastFrame())
                player.seek(scene, 0);
            player.playing = !player.playing;
        }
    };
} // namespace viewer
