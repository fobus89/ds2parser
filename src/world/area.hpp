#pragma once

#include <string>
#include <vector>

namespace world
{
    // Локация — несколько комнат одного места: город, подземелье, кусок открытого мира.
    //
    //   name  = "TriStone"                                    название места в игре (см. Territory)
    //   code  = "Z1_MakersVillage"                            обозначение места в игре
    //   rooms = ["world_z1_twn_ent", "world_z1_twn_r02", ...] имена пакетов-комнат в maps.upak
    //   objectRooms = ["world_z1_twn_rm01", "world_z1_twn_door"]  регионы без своей комнаты: геометрии у них нет,
    //                                                         только расставленное (манекены, двери между комнатами)
    // У комнат, которых нет ни в одной территории игры, названия нет: name и code — общее начало
    // имён регионов ("Z2_OS").
    struct Area
    {
        std::string name;
        std::string code;
        std::string world;              // мир из worlds.bin: "world", "z2_world", "dlc1_world"
        std::vector<std::string> rooms;
        std::vector<std::string> objectRooms;
    };
} // namespace world
