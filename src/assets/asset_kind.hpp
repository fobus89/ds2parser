#pragma once

#include <cstdint>
#include <string_view>

namespace assets
{
    // Что за ресурс модели. Отличается от upak::ResourceKind: тот — тип файла по подписи,
    // а этот — роль ресурса в модели (BOD бывает и описанием части, и материалом).
    enum class AssetKind : std::uint8_t
    {
        Description, // BOD класса Object3D: части модели, скелет, MeshName
        Mesh,        // меш части (RAW, формат ещё не разобран)
        Material,    // BOD класса Material: шейдер и текстуры
        Texture,     // DDS
        Animation,   // ANM
    };

    [[nodiscard]] constexpr std::string_view kindName(AssetKind k) noexcept
    {
        switch (k)
        {
        case AssetKind::Description: return "описание";
        case AssetKind::Mesh: return "меш";
        case AssetKind::Material: return "материал";
        case AssetKind::Texture: return "текстура";
        case AssetKind::Animation: return "анимация";
        }
        return "?";
    }

    // Что выбрать из модели — как список столбцов в SELECT. Можно складывать: Meshes | Textures.
    enum class Select : std::uint32_t
    {
        None = 0,
        Descriptions = 1u << 0,
        Meshes = 1u << 1,
        Materials = 1u << 2,
        Textures = 1u << 3,
        Animations = 1u << 4,
        All = Descriptions | Meshes | Materials | Textures | Animations,
    };

    [[nodiscard]] constexpr Select operator|(Select a, Select b) noexcept
    {
        return static_cast<Select>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
    }

    [[nodiscard]] constexpr bool has(Select set, Select what) noexcept
    {
        return (static_cast<std::uint32_t>(set) & static_cast<std::uint32_t>(what)) != 0;
    }

    [[nodiscard]] constexpr Select selectFor(AssetKind k) noexcept
    {
        switch (k)
        {
        case AssetKind::Description: return Select::Descriptions;
        case AssetKind::Mesh: return Select::Meshes;
        case AssetKind::Material: return Select::Materials;
        case AssetKind::Texture: return Select::Textures;
        case AssetKind::Animation: return Select::Animations;
        }
        return Select::None;
    }
} // namespace assets
