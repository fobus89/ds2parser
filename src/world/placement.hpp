#pragma once

#include <cstdint>
#include <string>

#include "layer.hpp"
#include "math3d.hpp"

namespace world
{
    // Один объект, расставленный в мире (строка слоя RegionLayer в worlds.bin).
    //
    // Лестница в Трёх Камнях:
    //   <StaticObject> Name = "Z1_Stair_B_STR_256x256_A_03", ObjectName = "Z1_Stair_B_STR_256x256_A",
    //                  PackageID = 10504, RegionID = 306, Position = [...], Rotation = [0, 0, 90]
    // Дверь (класс из scripts.obsp, своё описание и меш у него в каталоге):
    //   <double_door>  Name = "Z1_MD1_Door_Rm02_to_Uppr_Lvl", RegionID = 38, Position = [...], Rotation = [0, 0, 270]
    // В пакет комнаты эти объекты не запечены: без них в комнате нет лестниц, дверей, статуй и мелких предметов.
    struct Placement
    {
        std::string className;       // "StaticObject" или имя класса игры ("double_door", "spawnpoint", "omnilight"...)
        std::string name;            // имя этого экземпляра
        std::string objectName;      // у StaticObject: имя описания (Object3D) в пакете packageId
        std::uint16_t packageId = 0; // у StaticObject: номер пакета (manifest.bin)
        std::uint32_t regionId = 0;  // в каком регионе стоит (Region::id)
        const Layer *layer = nullptr; // слой, в котором объект записан: имя и пакеты, где искать его класс
        math3d::Mat4 matrix{};       // объект → мир: Position, Rotation (градусы), Scale
    };
} // namespace world
