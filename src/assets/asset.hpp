#pragma once

#include <string>

#include "asset_kind.hpp"
#include "media.hpp"

namespace assets
{
    // Один ресурс модели и то, через что он найден.
    //
    //   kind=Texture  name="base_eyes_diff"  via="Base_EyesA01"         (материал)
    //   kind=Mesh     name="base_bodya"      via="armor/base_bodya"     (часть модели)
    //   kind=Animation name="D_Rope_Slide"   via="death/death_animations" (список анимаций)
    struct Asset
    {
        AssetKind kind = AssetKind::Mesh;
        std::string name;              // имя ресурса внутри пакета
        std::string via;               // откуда пришла связь
        upak::FoundResource resource;  // пакет и запись; данные — resource.data()
    };
} // namespace assets
