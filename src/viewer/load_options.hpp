#pragma once

namespace viewer
{
    // Что ставить в комнату и локацию кроме геометрии из её пакета.
    struct LoadOptions
    {
        bool placed = true; // расставленные предметы из worlds.bin: лестницы, двери, ящики
        bool ground = true; // земля: куски плиток ландшафта под комнатой
    };
} // namespace viewer
