#pragma once

#include <algorithm>
#include <exception>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "animation_player.hpp"
#include "camera.hpp"
#include "catalog.hpp"
#include "data_paths.hpp"
#include "inspector_panel.hpp"
#include "load_options.hpp"
#include "media.hpp"
#include "model_exporter.hpp"
#include "model_list_panel.hpp"
#include "model_scene.hpp"
#include "room_ground.hpp"
#include "room_links.hpp"
#include "room_objects.hpp"
#include "scene_loader.hpp"
#include "worlds.hpp"
#include "render_options.hpp"
#include "renderer.hpp"
#include "texture_enhancer.hpp"
#include "theme.hpp"
#include "timeline_bar.hpp"
#include "window.hpp"

namespace viewer
{
    // Вьювер моделей: список слева, 3D-окно по центру, свойства справа.
    //
    //   viewer::App app{paths};
    //   app.run("Death");
    //
    // Сам ничего не разбирает: каталог даёт список, SceneLoader — модель на видеокарте,
    // ModelExporter — файл .glb. Управление в 3D-окне: левая кнопка — вращать,
    // правая или средняя — двигать, колесо — приближать, F — показать целиком,
    // пробел — пуск и пауза анимации.
    class App
    {
    public:
        explicit App(const DataPaths &paths)
            : paths_{paths}, cat_{paths.scripts(), paths.manifest(), paths.worlds()}, media_{paths.gameData, cat_.manifest()},
              window_{1440, 900, "Darksiders II — модели"}, interface_{window_},
              worlds_{openWorlds(paths, linksProblem_)},
              loader_{cat_, media_, Window::hasExtension("GL_EXT_texture_compression_s3tc"),
                      worlds_ ? &worlds_->objects : nullptr, worlds_ ? &worlds_->ground : nullptr},
              enhancer_{paths, media_}
        {
            for (const auto &entry : cat_.entries())
                if (entry.kind == catalog::Entry::Kind::Room)
                    rooms_.emplace(entry.name, &entry);
        }

        // startModel — имя модели, которую открыть сразу (пусто — ничего не открывать)
        void run(std::string_view startModel)
        {
            if (const auto found = cat_.search(startModel); !startModel.empty() && !found.empty())
            {
                const auto index = static_cast<std::size_t>(found.front() - cat_.entries().data());
                select(index);
                list_.reveal(cat_, index);
            }

            while (!window_.shouldClose())
            {
                window_.pollEvents();
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();

                const auto &io = ImGui::GetIO();
                const float left = (std::min)(kListWidth, io.DisplaySize.x * 0.3f);
                const float right = (std::min)(kInspectorWidth, io.DisplaySize.x * 0.3f);
                const float center = io.DisplaySize.x - left - right;

                if (const auto picked = list_.draw(cat_, selected_, {0, 0}, {left, io.DisplaySize.y}))
                    select(*picked);
                const auto actions = inspector_.draw(scene_ ? &*scene_ : nullptr, player_, enhancer_, options_, status_,
                                                     {left + center, 0},
                                                     {right, io.DisplaySize.y});
                if (actions.frame || (ImGui::IsKeyPressed(ImGuiKey_F, false) && !io.WantTextInput))
                    frame();
                if (actions.exportModel)
                    exportSelected();
                if (actions.neighbours && selected_)
                {
                    withNeighbours_ = *actions.neighbours;
                    select(*selected_);
                }
                if ((actions.placed || actions.ground) && selected_)
                {
                    loadOptions_.placed = actions.placed.value_or(loadOptions_.placed);
                    loadOptions_.ground = actions.ground.value_or(loadOptions_.ground);
                    select(*selected_);
                }
                if (scene_)
                {
                    if (actions.enhance == true)
                        enhancer_.start(*scene_);
                    else if (actions.enhance == false)
                    {
                        enhancer_.cancel();
                        scene_->enhanced = false;
                    }
                    enhancer_.update(*scene_);
                }

                // полоса проигрывания занимает низ 3D-окна
                const float timeline = scene_ && !scene_->clips.empty() ? TimelineBar::kHeight : 0;
                if (scene_ && timeline > 0)
                {
                    if (actions.clip)
                        player_.select(*scene_, *actions.clip);
                    if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !io.WantTextInput)
                        TimelineBar::toggle(*scene_, player_);
                    timeline_.draw(*scene_, player_, {left, io.DisplaySize.y - timeline}, {center, timeline});
                    player_.update(*scene_, io.DeltaTime);
                }

                moveCamera(left, center, io.DisplaySize.y - timeline);
                drawOverlay(left, center, io.DisplaySize.y - timeline);

                ImGui::Render();
                int width = 0, height = 0;
                glfwGetFramebufferSize(window_.handle(), &width, &height);
                glViewport(0, 0, width, height);
                glClearColor(0.094f, 0.098f, 0.122f, 1);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

                // панели заданы в точках окна, OpenGL считает в пикселях (на Retina их вдвое больше)
                const auto scale = io.DisplayFramebufferScale;
                const int bottom = static_cast<int>(timeline * scale.y);
                renderer_.draw(scene_ ? &*scene_ : nullptr, camera_, options_, static_cast<int>(left * scale.x), bottom,
                               static_cast<int>(center * scale.x), height - bottom);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                window_.swapBuffers();
            }
        }

    private:
        static constexpr float kListWidth = 330;
        static constexpr float kInspectorWidth = 400;

        // worlds.bin и то, что из него нужно вьюверу: соседи комнат и расставленные в них предметы
        struct WorldData
        {
            world::Worlds worlds;
            world::RoomLinks links{worlds};
            world::RoomObjects objects{worlds};
            world::RoomGround ground{worlds};

            explicit WorldData(const std::filesystem::path &path) : worlds{path} {}
        };

        // без worlds.bin комнаты открываются, но по одной и без расставленных предметов
        static std::unique_ptr<WorldData> openWorlds(const DataPaths &paths, std::string &problem)
        {
            try
            {
                return std::make_unique<WorldData>(paths.worlds());
            }
            catch (const std::exception &ex)
            {
                problem = ex.what();
                return nullptr;
            }
        }

        // ImGui: создаётся после окна, закрывается до него
        struct Interface
        {
            explicit Interface(const Window &window)
            {
                IMGUI_CHECKVERSION();
                ImGui::CreateContext();
                ImGui::GetIO().IniFilename = nullptr; // не оставлять imgui.ini в рабочей папке
                ImGui_ImplGlfw_InitForOpenGL(window.handle(), true);
                ImGui_ImplOpenGL3_Init("#version 330 core");
                applyTheme();
                loadSystemFont(15);
            }

            ~Interface()
            {
                ImGui_ImplOpenGL3_Shutdown();
                ImGui_ImplGlfw_Shutdown();
                ImGui::DestroyContext();
            }

            Interface(const Interface &) = delete;
            Interface &operator=(const Interface &) = delete;
        };

        // загрузить модель; прежняя вместе с её мешами и текстурами освобождается
        void select(std::size_t index)
        {
            const auto &entry = cat_.entries()[index];
            selected_ = index;
            status_.clear();
            error_.clear();
            player_.reset();
            enhancer_.cancel();
            scene_.reset();
            try
            {
                // локация — это все её комнаты; у комнаты соседи грузятся по галочке
                const bool isArea = entry.kind == catalog::Entry::Kind::Area;
                const auto around = isArea ? cat_.rooms(entry) : neighbours(entry);
                std::span<const catalog::Entry *const> shown{around};
                if (!isArea && !withNeighbours_)
                    shown = {};
                scene_.emplace(loader_.load(entry, shown, loadOptions_));
                scene_->neighbours = isArea ? 0 : around.size();
                if (entry.kind == catalog::Entry::Kind::Room && !worlds_)
                    scene_->problems.push_back("соседние комнаты недоступны: " + linksProblem_);
            }
            catch (const std::exception &ex)
            {
                media_.releasePackages();
                error_ = std::format("Не удалось загрузить {}: {}", entry.name, ex.what());
            }
            frame();
        }

        // соседние комнаты записи (по worlds.bin), для которых есть пакет; у моделей соседей нет
        [[nodiscard]] std::vector<const catalog::Entry *> neighbours(const catalog::Entry &entry) const
        {
            std::vector<const catalog::Entry *> out;
            if (entry.kind != catalog::Entry::Kind::Room || !worlds_)
                return out;
            for (const auto &name : worlds_->links.neighbours(entry.name))
                if (const auto it = rooms_.find(name); it != rooms_.end())
                    out.push_back(it->second);
            return out;
        }

        void frame()
        {
            Vec3 lo{}, hi{};
            if (scene_ && scene_->bounds(lo, hi))
                camera_.frame(lo, hi);
        }

        void exportSelected()
        {
            if (!scene_ || !scene_->entry)
                return;
            try
            {
                std::filesystem::create_directories(paths_.exportDir);
                // что на экране, то и в файле: комната с соседями выгружается вместе с ними
                const bool isArea = scene_->entry->kind == catalog::Entry::Kind::Area;
                const auto around = isArea                           ? cat_.rooms(*scene_->entry)
                                    : scene_->neighboursLoaded != 0 ? neighbours(*scene_->entry)
                                                                    : std::vector<const catalog::Entry *>{};
                const auto path =
                    paths_.exportDir / (scene_->entry->name + (around.empty() || isArea ? "" : "_region") + ".glb");
                gltf::ExportOptions options;
                options.effects = std::ranges::any_of(scene_->parts, [](const ScenePart &p) { return p.effect && p.visible; });
                const auto result = gltf::ModelExporter{cat_, media_, scene_->withPlaced ? &worlds_->objects : nullptr,
                                                         scene_->withGround ? &worlds_->ground : nullptr}
                                       .exportModel(*scene_->entry, path, options, around);
                status_ = std::format("Записано: {} ({:.1f} МБ, частей {}, мешей {})", path.string(),
                                      static_cast<double>(result.fileBytes) / (1024.0 * 1024.0), result.parts,
                                      result.meshes);
            }
            catch (const std::exception &ex)
            {
                status_ = std::format("Экспорт не удался: {}", ex.what());
            }
            media_.releasePackages();
        }

        // мышь в 3D-окне: left и width — его границы по горизонтали в точках окна
        void moveCamera(float left, float width, float height)
        {
            const auto &io = ImGui::GetIO();
            const bool inside = io.MousePos.x >= left && io.MousePos.x < left + width && io.MousePos.y >= 0 &&
                                io.MousePos.y < height;
            if (inside && !io.WantCaptureMouse)
            {
                if (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2))
                    dragging_ = true;
                if (io.MouseWheel != 0)
                    camera_.zoom(io.MouseWheel);
            }
            const bool rotating = ImGui::IsMouseDown(0), panning = ImGui::IsMouseDown(1) || ImGui::IsMouseDown(2);
            if (!rotating && !panning)
                dragging_ = false;
            if (!dragging_)
                return;
            if (rotating)
                camera_.rotate(io.MouseDelta.x, io.MouseDelta.y);
            else
                camera_.pan(io.MouseDelta.x, io.MouseDelta.y, height);
        }

        // подписи поверх 3D-окна
        void drawOverlay(float left, float width, float height) const
        {
            auto *draw = ImGui::GetBackgroundDrawList();
            const auto dim = ImGui::GetColorU32(color::kDim);
            draw->PushClipRect({left, 0}, {left + width, height}, true);
            draw->AddText({left + 16, height - 30}, dim, "ЛКМ — вращать  ·  ПКМ — двигать  ·  колесо — масштаб  ·  F — целиком  ·  пробел — пуск и пауза");
            if (!error_.empty())
                draw->AddText(nullptr, 0, {left + 16, 16}, ImGui::GetColorU32(color::kWarning), error_.c_str(), nullptr,
                              width - 32);
            else if (scene_ && scene_->parts.empty())
                draw->AddText({left + 16, 16}, dim, "Показывать нечего: мешей не нашлось (плитки ландшафта пока не разобраны)");
            draw->PopClipRect();
        }

        DataPaths paths_;
        catalog::Catalog cat_;
        upak::Media media_;
        Window window_;
        Interface interface_;
        std::unordered_map<std::string_view, const catalog::Entry *> rooms_; // комнаты каталога по имени пакета
        std::string linksProblem_;                                          // почему worlds.bin не прочитан
        std::unique_ptr<WorldData> worlds_;                                 // пусто — worlds.bin не прочитан
        bool withNeighbours_ = false;                                       // грузить комнату вместе с соседними
        LoadOptions loadOptions_;                                           // ставить ли в комнаты расставленное и землю
        SceneLoader loader_;
        TextureEnhancer enhancer_;
        Renderer renderer_;
        ModelListPanel list_;
        InspectorPanel inspector_;
        TimelineBar timeline_;
        AnimationPlayer player_;
        Camera camera_;
        RenderOptions options_;
        std::optional<ModelScene> scene_; // объявлена после окна: её буферы удаляются, пока жив контекст OpenGL
        std::optional<std::size_t> selected_;
        std::string status_;
        std::string error_;
        bool dragging_ = false;
    };
} // namespace viewer
