#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "file_reader.hpp"

namespace anim
{
    // Ключ: значение в момент frame (номер кадра от начала клипа).
    template <class T>
    struct Key
    {
        std::uint32_t frame = 0;
        T value{};
    };

    using Quaternion = std::array<float, 4>; // x, y, z, w
    using Vector = std::array<float, 3>;

    // Дорожка анимации: как во времени движется одна кость (узел скелета).
    //
    // Запись дорожки в файле (все выравнивания считаются от начала ресурса):
    //   u8  flags          биты: 1 — кость названа строкой, иначе хешем; 2 — есть смещения;
    //                      4 — есть масштаб; 8 — есть доп. данные; 16 — смещения мелкие (×1/32);
    //                      32 — к поворотам прибавляется половина шага (+128)
    //   имя кости          при бите 1 — строка с нулём в конце; иначе выравнивание на 8 и u64 хеш имени
    //   выравнивание на 2, i16 weight (32767 = 1.0), u16 число ключей поворота
    //   ПОВОРОТЫ (сжаты группами):
    //     группы по 4 байта, пока не наберётся число ключей:
    //       байты 0..2 — по оси: старшие 2 бита — множитель дельты (1, 2, 4 или 16),
    //                    младшие 6 бит со знаком — база оси;
    //       байт 3     — старшие 2 бита: какая из компонент кватерниона восстановлена
    //                    (перестановка), младшие 6 бит: число ключей группы минус 1
    //     дельты: 3 байта со знаком на ключ
    //     времена: 1 байт на ключ — сколько кадров прошло с предыдущего ключа
    //     выравнивание на 2
    //     Значение оси = база × 256 + поправка + множитель × дельта (+128 при бите 32),
    //     где поправка плавно ведёт базу к базе следующей группы; итог × kQuaternionScale.
    //     Четвёртая компонента = sqrt(1 - сумма квадратов трёх).
    //   СМЕЩЕНИЯ (при бите 2): u16 число ключей; группы: u16 сколько ключей, 3 × i16 база;
    //     дельты 3 байта со знаком на ключ; времена 1 байт на ключ.
    //     Значение = дельта × kTranslationDelta + база × 0.5 (при бите 16 всё × 1/32).
    //   МАСШТАБ (при бите 4): u16 число ключей; 3 числа half-float на ключ; времена; выравнивание на 2.
    //   ДОП. ДАННЫЕ (при бите 8): u16 число, столько же u16. Назначение не установлено.
    struct Track
    {
        static constexpr std::uint8_t kNamed = 1, kHasTranslations = 2, kHasScales = 4, kHasExtra = 8,
                                      kSmallTranslations = 16, kHalfStep = 32;
        static constexpr float kQuaternionScale = 0x1.6a1538p-14f; // 0x38B50A9C: sqrt(2) / 16384
        static constexpr float kTranslationDelta = 0x1.0624dep-5f; // 0x3D03126F: 0.032

        std::uint8_t flags = 0;
        std::string boneName;                  // если кость названа строкой
        std::optional<std::uint64_t> boneHash; // иначе — хеш её имени
        float weight = 1;
        std::vector<Key<Quaternion>> rotations;
        std::vector<Key<Vector>> translations;
        std::vector<Key<Vector>> scales;
        std::vector<std::uint16_t> extra;

        explicit Track(FileReader &r)
        {
            flags = r.read_le<std::uint8_t>();
            if (flags & kNamed)
                boneName = readCString(r);
            else
            {
                align(r, 8);
                boneHash = r.read_le<std::uint64_t>();
            }
            align(r, 2);
            weight = static_cast<float>(r.read_le<std::int16_t>()) / 32767.0f;

            readRotations(r);
            if (flags & kHasTranslations)
                readTranslations(r);
            if (flags & kHasScales)
                readScales(r);
            if (flags & kHasExtra)
            {
                const auto count = r.read_le<std::uint16_t>();
                extra.reserve(count);
                for (std::uint16_t i = 0; i < count; ++i)
                    extra.push_back(r.read_le<std::uint16_t>());
            }
        }

        // строка до нулевого байта
        static std::string readCString(FileReader &r)
        {
            std::string out;
            for (auto c = r.read_le<std::uint8_t>(); c != 0; c = r.read_le<std::uint8_t>())
                out.push_back(static_cast<char>(c));
            return out;
        }

    private:
        static void align(FileReader &r, std::size_t step) { r.seek((r.tell() + step - 1) / step * step); }

        // число из bits бит со знаком
        static int signedBits(unsigned value, unsigned bits) noexcept
        {
            return (value & (1u << (bits - 1))) ? static_cast<int>(value) - static_cast<int>(1u << bits)
                                                : static_cast<int>(value);
        }

        // времена ключей: в файле — шаги в кадрах, наружу — кадр от начала
        static std::vector<std::uint32_t> readFrames(FileReader &r, std::size_t count)
        {
            std::vector<std::uint32_t> frames(count);
            std::uint32_t frame = 0;
            for (auto &out : frames)
                out = frame += r.read_le<std::uint8_t>();
            return frames;
        }

        void readRotations(FileReader &r)
        {
            struct Group
            {
                std::array<std::uint8_t, 4> header{};
                std::size_t first = 0;
            };
            const std::size_t count = r.read_le<std::uint16_t>();
            std::vector<Group> groups;
            for (std::size_t total = 0; total < count;)
            {
                Group group;
                r.read(group.header);
                group.first = total;
                total += (group.header[3] & 63u) + 1u;
                if (total > count)
                    throw std::runtime_error("ANM: в группах поворотов больше ключей, чем обещано");
                groups.push_back(group);
            }
            const auto deltas = r.next(count * 3);
            const auto frames = readFrames(r, count);
            align(r, 2);

            static constexpr std::array<int, 4> kMultiplier{1, 2, 4, 16};
            // какая компонента восстановлена: 0 → w,x,y,z ... 3 → x,y,z,w
            static constexpr std::array<std::array<unsigned, 4>, 4> kOrder{
                {{3, 0, 1, 2}, {0, 3, 1, 2}, {0, 1, 3, 2}, {0, 1, 2, 3}}};

            rotations.reserve(count);
            std::size_t g = 0;
            for (std::size_t k = 0; k < count; ++k)
            {
                while (g + 1 < groups.size() && k >= groups[g + 1].first)
                    ++g;
                const auto &group = groups[g];
                const auto &next = groups[(std::min)(g + 1, groups.size() - 1)];
                float fraction = 0; // насколько ключ продвинулся от начала своей группы к следующей, в 1/256
                if (g + 1 < groups.size())
                {
                    const auto span = frames[next.first] - frames[group.first];
                    if (span == 0)
                        throw std::runtime_error("ANM: две группы поворотов начинаются в одном кадре");
                    fraction = static_cast<float>(frames[k] - frames[group.first]) * 256.0f / static_cast<float>(span);
                }

                std::array<float, 4> raw{};
                float squares = 0;
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    const int base = signedBits(group.header[axis] & 63u, 6);
                    const int nextBase = signedBits(next.header[axis] & 63u, 6);
                    const int correction = static_cast<int>(std::trunc(static_cast<float>(nextBase - base) * fraction));
                    const int value = base * 256 + correction +
                                      kMultiplier[group.header[axis] >> 6] * signedBits(deltas[k * 3 + axis], 8) +
                                      ((flags & kHalfStep) ? 128 : 0);
                    raw[axis] = static_cast<float>(signedBits(static_cast<unsigned>(value) & 0xFFFFu, 16)) * kQuaternionScale;
                    squares += raw[axis] * raw[axis];
                }
                raw[3] = std::sqrt(1.0f - (std::min)(squares, 1.0f));

                Quaternion q{};
                for (std::size_t i = 0; i < 4; ++i)
                    q[i] = raw[kOrder[group.header[3] >> 6][i]];
                rotations.push_back({frames[k], q});
            }
        }

        void readTranslations(FileReader &r)
        {
            struct Group
            {
                std::size_t end = 0;
                std::array<std::int16_t, 3> base{};
            };
            const std::size_t count = r.read_le<std::uint16_t>();
            std::vector<Group> groups;
            for (std::size_t total = 0; total < count;)
            {
                const std::size_t size = r.read_le<std::uint16_t>();
                if (size == 0 || size > count - total)
                    throw std::runtime_error("ANM: неверный размер группы смещений");
                Group group;
                group.end = total += size;
                for (auto &value : group.base)
                    value = r.read_le<std::int16_t>();
                groups.push_back(group);
            }
            const auto deltas = r.next(count * 3);
            const auto frames = readFrames(r, count);

            const float scale = (flags & kSmallTranslations) ? 1.0f / 32.0f : 1.0f;
            translations.reserve(count);
            std::size_t g = 0;
            for (std::size_t k = 0; k < count; ++k)
            {
                while (k >= groups[g].end)
                    ++g;
                Vector v{};
                for (std::size_t axis = 0; axis < 3; ++axis)
                    v[axis] = (static_cast<float>(signedBits(deltas[k * 3 + axis], 8)) * kTranslationDelta +
                               static_cast<float>(groups[g].base[axis]) * 0.5f) *
                              scale;
                translations.push_back({frames[k], v});
            }
        }

        // 16-битное число с плавающей точкой → float
        static float halfToFloat(std::uint16_t half) noexcept
        {
            const int exponent = (half >> 10) & 31;
            const float mantissa = static_cast<float>(half & 1023u);
            float value = 0;
            if (exponent == 0)
                value = std::ldexp(mantissa, -24);
            else if (exponent == 31)
                value = mantissa == 0 ? INFINITY : NAN;
            else
                value = std::ldexp(mantissa + 1024.0f, exponent - 25);
            return (half & 0x8000u) ? -value : value;
        }

        void readScales(FileReader &r)
        {
            const std::size_t count = r.read_le<std::uint16_t>();
            std::vector<Vector> values(count);
            for (auto &v : values)
                for (auto &component : v)
                    component = halfToFloat(r.read_le<std::uint16_t>());
            const auto frames = readFrames(r, count);
            align(r, 2);
            scales.reserve(count);
            for (std::size_t k = 0; k < count; ++k)
                scales.push_back({frames[k], values[k]});
        }
    };
} // namespace anim
