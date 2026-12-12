#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "catalog_entry.hpp"
#include "clip.hpp"
#include "gpu_mesh.hpp"
#include "math.hpp"
#include "model_skeleton.hpp"
#include "scene_clip.hpp"
#include "scene_material.hpp"
#include "scene_part.hpp"
#include "scene_texture.hpp"

namespace viewer
{
    // То, что сейчас показано в 3D-окне: модель или комната (одна или с соседними), загруженная
    // на видеокарту. Живёт, пока выбрана в списке. Собирает её SceneLoader.
    struct ModelScene
    {
        const catalog::Entry *entry = nullptr;         // что выбрано в списке
        // По одному на загруженную запись каталога (первый — у entry) и на каждый расставленный предмет.
        // Части держат указатели на их матрицы.
        std::vector<assets::ModelSkeleton> skeletons;
        std::vector<GpuMesh> meshes;  // геометрия: одна на часть меша, сколько бы раз она ни стояла в сцене
        std::vector<ScenePart> parts;
        std::vector<SceneClip> clips; // по алфавиту
        std::vector<SceneMaterial> materials;
        std::vector<SceneTexture> textures;
        std::vector<std::string> problems; // не найденные связи и то, что не загрузилось
        bool enhanced = false;             // показывать улучшенные текстуры (у каких они есть)
        std::size_t neighbours = 0;        // сколько соседних комнат есть у entry (по worlds.bin)
        std::size_t neighboursLoaded = 0;  // сколько из них загружено в эту сцену
        bool withPlaced = false;           // комнаты загружены вместе с тем, что в них расставлено (worlds.bin)
        std::size_t placed = 0;            // сколько расставленных предметов стоит в сцене: лестницы, двери, ящики
        bool withGround = false;           // под комнаты подложена земля (плитки ландшафта)
        std::size_t groundPatches = 0;     // сколько кусков земли в сцене
        double loadMs = 0;
        std::size_t packagesOpened = 0;
        std::size_t unpackedBytes = 0;

        // привязать клип к скелету выбранной модели; возвращает число дорожек, нашедших кость
        std::size_t bind(const anim::Clip &clip) { return skeletons.empty() ? 0 : skeletons.front().bind(clip); }

        // поставить модель в кадр привязанного клипа
        void pose(const anim::Clip &clip, float frame)
        {
            if (!skeletons.empty())
                skeletons.front().pose(clip, frame);
            refresh();
        }

        // вернуть позу покоя
        void rest()
        {
            for (auto &skeleton : skeletons)
                skeleton.rest();
            refresh();
        }

        // коробка вокруг видимых частей в позе покоя; false — показывать нечего
        [[nodiscard]] bool bounds(Vec3 &lo, Vec3 &hi) const noexcept
        {
            bool any = false;
            for (const auto &part : parts)
            {
                if (!part.visible)
                    continue;
                const auto a = part.boundsMin, b = part.boundsMax;
                lo = any ? Vec3{(std::min)(lo.x, a.x), (std::min)(lo.y, a.y), (std::min)(lo.z, a.z)} : a;
                hi = any ? Vec3{(std::max)(hi.x, b.x), (std::max)(hi.y, b.y), (std::max)(hi.z, b.z)} : b;
                any = true;
            }
            return any;
        }

    private:
        // пересчитать матрицы частей под текущую позу скелетов
        void refresh()
        {
            for (auto &part : parts)
                part.placement.refresh();
        }
    };
} // namespace viewer
