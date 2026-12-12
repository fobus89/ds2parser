#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>

#include "clip.hpp"
#include "model_scene.hpp"

namespace viewer
{
    // Проигрывает выбранный клип на модели: ведёт время и ставит скелет сцены в нужный кадр.
    //
    //   player.select(scene, 12);      // разобрать клип №12 из scene.clips и запустить
    //   player.update(scene, dt);      // каждый кадр окна
    //   player.stop(scene);            // вернуть позу покоя
    //
    // Время идёт в кадрах клипа (дробных): между ключами значения плавно смешиваются.
    class AnimationPlayer
    {
    public:
        bool playing = false;
        bool loop = true;
        float speed = 1; // 1 — как в игре

        // модель сменилась: клип прежней модели больше не годится
        void reset() noexcept
        {
            clip_.reset();
            selected_.reset();
            error_.clear();
            boundTracks_ = 0;
            frame_ = 0;
            playing = false;
        }

        // выбрать клип scene.clips[index] и запустить с начала
        void select(ModelScene &scene, std::size_t index)
        {
            reset();
            selected_ = index;
            try
            {
                clip_.emplace(scene.clips[index].bytes);
                boundTracks_ = scene.bind(*clip_);
                playing = true;
                scene.pose(*clip_, frame_);
            }
            catch (const std::exception &ex)
            {
                clip_.reset();
                scene.rest();
                error_ = ex.what();
            }
        }

        // снять клип и вернуть позу покоя
        void stop(ModelScene &scene)
        {
            reset();
            scene.rest();
        }

        // seconds — сколько прошло с прошлого кадра окна
        void update(ModelScene &scene, float seconds)
        {
            if (!clip_ || !playing)
                return;
            const float last = clip_->lastFrame();
            float frame = frame_ + seconds * static_cast<float>(clip_->header.fps) * speed;
            if (frame >= last)
            {
                if (loop && last > 0)
                    frame = std::fmod(frame, last);
                else
                {
                    frame = last;
                    playing = false;
                }
            }
            seek(scene, frame);
        }

        // перейти к кадру
        void seek(ModelScene &scene, float frame)
        {
            if (!clip_)
                return;
            frame_ = std::clamp(frame, 0.0f, clip_->lastFrame());
            scene.pose(*clip_, frame_);
        }

        [[nodiscard]] const anim::Clip *clip() const noexcept { return clip_ ? &*clip_ : nullptr; }
        [[nodiscard]] std::optional<std::size_t> selected() const noexcept { return selected_; }
        [[nodiscard]] float frame() const noexcept { return frame_; }
        [[nodiscard]] std::size_t boundTracks() const noexcept { return boundTracks_; } // дорожек, нашедших свою кость
        [[nodiscard]] const std::string &error() const noexcept { return error_; }

    private:
        std::optional<anim::Clip> clip_;
        std::optional<std::size_t> selected_; // номер в ModelScene::clips
        float frame_ = 0;
        std::size_t boundTracks_ = 0;
        std::string error_;
    };
} // namespace viewer
