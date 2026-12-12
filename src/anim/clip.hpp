#pragma once

#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "clip_header.hpp"
#include "file_reader.hpp"
#include "track.hpp"

namespace anim
{
    // Клип анимации — ресурс пакета с подписью "ANM".
    //
    //   заголовок (ClipHeader)   16 байт
    //   name                     "D_Ledge_Jump_Up_Rt_LandUp" — строка с нулём в конце
    //   дорожки (Track) подряд до конца ресурса, по одной на кость
    //
    // Время в ключах дорожек — номер кадра от начала клипа. Клип длиной frameCount занимает кадры
    // 0 .. frameCount - 1: у 1014 из 1057 клипов Смерти последний ключ стоит ровно в кадре frameCount - 1.
    // Дорожка, которая кончилась раньше, держит своё последнее значение. У ~40 клипов ключи уходят
    // за frameCount (на 1..46 кадров) — этот хвост не проигрывается.
    struct Clip
    {
        ClipHeader header;
        std::string name;
        std::vector<Track> tracks;

        explicit Clip(std::span<const unsigned char> bytes)
        {
            FileReader r{bytes};
            header = ClipHeader{r};
            if (ClipHeader::kSize + std::size_t{header.dataLength} != bytes.size())
                throw std::runtime_error("ANM: длина в заголовке не сходится с размером ресурса");

            name = Track::readCString(r);
            while (!r.eof())
                tracks.emplace_back(r);
        }

        // последний кадр, который проигрывается
        [[nodiscard]] float lastFrame() const noexcept { return static_cast<float>(header.frameCount - 1); }
    };
} // namespace anim
