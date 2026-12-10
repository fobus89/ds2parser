#pragma once

#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace upak
{
    // Тип ресурса определяется по первым байтам распакованных данных.
    // У меша своей подписи нет — он попадает в Raw (проверка: mesh::Mesh::looksLike).
    // В Raw попадает и физика Havok — у неё внутри видны имена вроде hkpShape.
    enum class ResourceKind : std::uint8_t
    {
        Bod, // "BOD"  — объект (как в scripts.obsp)
        Anm, // "ANM"  — анимация
        Dds, // "DDS " — текстура
        Loc, // "LOC"
        Smf, // "SMF\0" — лежит рядом с мешем под тем же именем; формат не разобран
        Raw, // без подписи: меш и прочее
    };

    [[nodiscard]] inline ResourceKind detectKind(std::span<const unsigned char> data) noexcept
    {
        const auto starts = [&](std::string_view sig) {
            return data.size() >= sig.size() && std::memcmp(data.data(), sig.data(), sig.size()) == 0;
        };
        if (starts("BOD"))
            return ResourceKind::Bod;
        if (starts("ANM"))
            return ResourceKind::Anm;
        if (starts("DDS "))
            return ResourceKind::Dds;
        if (starts("LOC"))
            return ResourceKind::Loc;
        if (starts(std::string_view{"SMF\0", 4}))
            return ResourceKind::Smf;
        return ResourceKind::Raw;
    }

    [[nodiscard]] constexpr std::string_view kindName(ResourceKind k) noexcept
    {
        switch (k)
        {
        case ResourceKind::Bod: return "BOD";
        case ResourceKind::Anm: return "ANM";
        case ResourceKind::Dds: return "DDS";
        case ResourceKind::Loc: return "LOC";
        case ResourceKind::Smf: return "SMF";
        case ResourceKind::Raw: return "RAW";
        }
        return "?";
    }
} // namespace upak
