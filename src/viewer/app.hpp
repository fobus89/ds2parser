#pragma once

#include <algorithm>
#include <exception>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "camera.hpp"
#include "catalog.hpp"
#include "data_paths.hpp"
#include "inspector_panel.hpp"
#include "media.hpp"
#include "model_exporter.hpp"
#include "model_list_panel.hpp"
#include "model_scene.hpp"
#include "renderer.hpp"
#include "theme.hpp"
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
    // правая или средняя — двигать, колесо — приближать, F — показать целиком.
    class App
    {
    public:
        explicit App(const DataPaths &paths)
            : paths_{paths}, cat_{paths.scripts, paths.manifest}, media_{paths.media, cat_.manifest()},
              window_{1440, 900, "Darksiders II — модели"}, interface_{window_},
              loader_{cat_, media_, Window::hasExtension("GL_EXT_texture_compression_s3tc")}
        {
        }

        // startModel — имя модели, которую открыть сразу (пусто — ничего не открывать)
        void run(std::string_view startModel)
        {
            if (const auto found = cat_.search(startModel); !startModel.empty() && !found.empty())
            {
                const auto index = static_cast<std::size_t>(found.front() - cat_.entries().data());
                select(index);
                list_.reveal(index);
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
                const auto actions = inspector_.draw(scene_ ? &*scene_ : nullptr, status_, {left + center, 0},
                                                     {right, io.DisplaySize.y});
                if (actions.frame || ImGui::IsKeyPressed(ImGuiKey_F, false))
                    frame();
                if (actions.exportModel)
                    exportSelected();

                moveCamera(left, center, io.DisplaySize.y);
                drawOverlay(left, center, io.DisplaySize.y);

                ImGui::Render();
                int width = 0, height = 0;
                glfwGetFramebufferSize(window_.handle(), &width, &height);
                glViewport(0, 0, width, height);
                glClearColor(0.094f, 0.098f, 0.122f, 1);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

                // панели заданы в точках окна, OpenGL считает в пикселях (на Retina их вдвое больше)
                const auto scale = io.DisplayFramebufferScale;
                renderer_.draw(scene_ ? &*scene_ : nullptr, camera_, static_cast<int>(left * scale.x), 0,
                               static_cast<int>(center * scale.x), height);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                window_.swapBuffers();
            }
        }

    private:
        static constexpr float kListWidth = 330;
        static constexpr float kInspectorWidth = 400;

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
            scene_.reset();
            try
            {
                scene_.emplace(loader_.load(entry));
            }
            catch (const std::exception &ex)
            {
                media_.releasePackages();
                error_ = std::format("Не удалось загрузить {}: {}", entry.name, ex.what());
            }
            frame();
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
                const auto path = paths_.exportDir / (scene_->entry->name + ".glb");
                gltf::ExportOptions options;
                options.effects = std::ranges::any_of(scene_->parts, [](const ScenePart &p) { return p.effect && p.visible; });
                const auto result = gltf::ModelExporter{cat_, media_}.exportModel(*scene_->entry, path, options);
                status_ = std::format("Записано: {} ({:.1f} МБ, частей {})", path.string(),
                                      static_cast<double>(result.fileBytes) / (1024.0 * 1024.0), result.parts);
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
            draw->AddText({left + 16, height - 30}, dim, "ЛКМ — вращать  ·  ПКМ — двигать  ·  колесо — масштаб  ·  F — целиком");
            if (!error_.empty())
                draw->AddText(nullptr, 0, {left + 16, 16}, ImGui::GetColorU32(color::kWarning), error_.c_str(), nullptr,
                              width - 32);
            else if (scene_ && scene_->parts.empty())
                draw->AddText({left + 16, 16}, dim, "У этой модели в media.upak нет мешей");
            draw->PopClipRect();
        }

        DataPaths paths_;
        catalog::Catalog cat_;
        upak::Media media_;
        Window window_;
        Interface interface_;
        SceneLoader loader_;
        Renderer renderer_;
        ModelListPanel list_;
        InspectorPanel inspector_;
        Camera camera_;
        std::optional<ModelScene> scene_; // объявлена после окна: её буферы удаляются, пока жив контекст OpenGL
        std::optional<std::size_t> selected_;
        std::string status_;
        std::string error_;
        bool dragging_ = false;
    };
} // namespace viewer
