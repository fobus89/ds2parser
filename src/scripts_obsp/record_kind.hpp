#pragma once

#include <cstdint>

namespace obsp
{
enum class RecordKind : std::uint8_t
{
    ClassDeclaration = 0,
    MixedObjects = 1, // Например, VisualList и ItemGeneratorTable
    CharacterMoveStateList = 2,
    SoundList = 3,
    AnimationList = 4,
    CharacterConditionalList = 5,
    InputWindowList = 6,
    HitInfoList = 7,
    ObjectDescription = 8, // Например, DeathDesc, WeaponDesc, ItemDesc
    ModuleSystem = 9,
    TerrainMaterialDesc = 14,
    FloatTable = 15,
};
static_assert(sizeof(RecordKind) == 1);
} // namespace obsp
