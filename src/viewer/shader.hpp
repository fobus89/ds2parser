#pragma once

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

#include "gl.hpp"
#include "math.hpp"

namespace viewer
{
    // Программа из вершинного и фрагментного шейдеров. Удаляется вместе с объектом.
    class Shader
    {
    public:
        Shader(const char *vertexSource, const char *fragmentSource)
        {
            const auto vertex = compile(GL_VERTEX_SHADER, vertexSource);
            const auto fragment = compile(GL_FRAGMENT_SHADER, fragmentSource);
            id_ = glCreateProgram();
            glAttachShader(id_, vertex);
            glAttachShader(id_, fragment);
            glLinkProgram(id_);
            glDeleteShader(vertex);
            glDeleteShader(fragment);

            GLint ok = 0;
            glGetProgramiv(id_, GL_LINK_STATUS, &ok);
            if (!ok)
            {
                const auto log = infoLog(id_, false);
                glDeleteProgram(id_);
                throw std::runtime_error("Шейдер: не собралась программа: " + log);
            }
        }

        ~Shader() { glDeleteProgram(id_); }
        Shader(const Shader &) = delete;
        Shader &operator=(const Shader &) = delete;

        void use() const noexcept { glUseProgram(id_); }

        void set(const char *name, const Mat4 &value) const noexcept
        {
            glUniformMatrix4fv(glGetUniformLocation(id_, name), 1, GL_FALSE, value.data());
        }
        void set(const char *name, Vec3 value) const noexcept
        {
            glUniform3f(glGetUniformLocation(id_, name), value.x, value.y, value.z);
        }
        void set(const char *name, float value) const noexcept { glUniform1f(glGetUniformLocation(id_, name), value); }
        void set(const char *name, int value) const noexcept { glUniform1i(glGetUniformLocation(id_, name), value); }

    private:
        static GLuint compile(GLenum type, const char *source)
        {
            const auto shader = glCreateShader(type);
            glShaderSource(shader, 1, &source, nullptr);
            glCompileShader(shader);
            GLint ok = 0;
            glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (!ok)
            {
                const auto log = infoLog(shader, true);
                glDeleteShader(shader);
                throw std::runtime_error("Шейдер: ошибка компиляции: " + log);
            }
            return shader;
        }

        static std::string infoLog(GLuint object, bool isShader)
        {
            GLint length = 0;
            if (isShader)
                glGetShaderiv(object, GL_INFO_LOG_LENGTH, &length);
            else
                glGetProgramiv(object, GL_INFO_LOG_LENGTH, &length);
            std::string log(static_cast<std::size_t>((std::max)(length, 1)), '\0');
            if (isShader)
                glGetShaderInfoLog(object, length, nullptr, log.data());
            else
                glGetProgramInfoLog(object, length, nullptr, log.data());
            return log;
        }

        GLuint id_ = 0;
    };
} // namespace viewer
