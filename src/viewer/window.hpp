#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

#include "gl.hpp"

namespace viewer
{
    // Окно с контекстом OpenGL 3.3 (core). Создаёт и закрывает GLFW.
    // На macOS такой запрос даёт OpenGL 4.1 — шейдеры версии 330 на нём работают.
    class Window
    {
    public:
        Window(int width, int height, const char *title)
        {
            glfwSetErrorCallback([](int, const char *description) { lastError() = description; });
            if (!glfwInit())
                throw std::runtime_error("GLFW: не удалось запуститься: " + lastError());

            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
            glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE); // без этого macOS не даст core-профиль
            glfwWindowHint(GLFW_SAMPLES, 4);                       // сглаживание краёв

            window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
            if (!window_)
            {
                const auto error = lastError();
                glfwTerminate();
                throw std::runtime_error("GLFW: не удалось создать окно: " + error);
            }
            glfwMakeContextCurrent(window_);
            glfwSwapInterval(1); // кадры в такт монитору

            if (!gladLoadGL(glfwGetProcAddress))
            {
                glfwDestroyWindow(window_);
                glfwTerminate();
                throw std::runtime_error("OpenGL: не удалось загрузить функции");
            }
        }

        ~Window()
        {
            glfwDestroyWindow(window_);
            glfwTerminate();
        }

        Window(const Window &) = delete;
        Window &operator=(const Window &) = delete;

        [[nodiscard]] GLFWwindow *handle() const noexcept { return window_; }
        [[nodiscard]] bool shouldClose() const noexcept { return glfwWindowShouldClose(window_) != 0; }
        void pollEvents() const noexcept { glfwPollEvents(); }
        void swapBuffers() const noexcept { glfwSwapBuffers(window_); }

        // есть ли у драйвера расширение (например, сжатые текстуры S3TC)
        [[nodiscard]] static bool hasExtension(std::string_view name)
        {
            GLint count = 0;
            glGetIntegerv(GL_NUM_EXTENSIONS, &count);
            for (GLint i = 0; i < count; ++i)
                if (const auto *extension = glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i));
                    extension && name == reinterpret_cast<const char *>(extension))
                    return true;
            return false;
        }

    private:
        static std::string &lastError()
        {
            static std::string error;
            return error;
        }

        GLFWwindow *window_ = nullptr;
    };
} // namespace viewer
