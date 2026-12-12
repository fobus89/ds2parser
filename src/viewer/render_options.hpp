#pragma once

namespace viewer
{
    // Что учитывать при освещении модели. Галочки в правой панели — чтобы сравнить «с» и «без».
    struct RenderOptions
    {
        bool normalMaps = true; // рельеф из карт нормалей (NormalMap1)
        bool specular = true;   // блики из карт блеска (SpecularMap1)
    };
} // namespace viewer
