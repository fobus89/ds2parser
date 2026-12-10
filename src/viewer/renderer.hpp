#pragma once

#include <cmath>
#include <vector>

#include "camera.hpp"
#include "gl.hpp"
#include "math.hpp"
#include "model_scene.hpp"
#include "shader.hpp"

namespace viewer
{
    // Рисует 3D-окно: фон, сетку пола и модель.
    // Свет привязан к камере (сверху-сбоку от неё), поэтому модель освещена с любой стороны.
    class Renderer
    {
    public:
        Renderer()
        {
            // один треугольник на весь экран — для фона
            const float corners[] = {-1, -1, 3, -1, -1, 3};
            glGenVertexArrays(1, &backgroundArray_);
            glGenBuffers(1, &backgroundBuffer_);
            glBindVertexArray(backgroundArray_);
            glBindBuffer(GL_ARRAY_BUFFER, backgroundBuffer_);
            glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

            // сетка: линии в квадрате -1..1 на плоскости z = 0, масштаб задаётся при рисовании
            std::vector<float> lines;
            for (int i = -kGridHalf; i <= kGridHalf; ++i)
            {
                const float t = static_cast<float>(i) / kGridHalf;
                lines.insert(lines.end(), {t, -1, 0, t, 1, 0, -1, t, 0, 1, t, 0});
            }
            gridVertexCount_ = static_cast<GLsizei>(lines.size() / 3);
            glGenVertexArrays(1, &gridArray_);
            glGenBuffers(1, &gridBuffer_);
            glBindVertexArray(gridArray_);
            glBindBuffer(GL_ARRAY_BUFFER, gridBuffer_);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(lines.size() * sizeof(float)), lines.data(),
                         GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
            glBindVertexArray(0);
        }

        ~Renderer()
        {
            glDeleteBuffers(1, &backgroundBuffer_);
            glDeleteVertexArrays(1, &backgroundArray_);
            glDeleteBuffers(1, &gridBuffer_);
            glDeleteVertexArrays(1, &gridArray_);
        }

        Renderer(const Renderer &) = delete;
        Renderer &operator=(const Renderer &) = delete;

        // x, y, width, height — прямоугольник 3D-окна в пикселях, y от нижнего края (как в OpenGL)
        void draw(const ModelScene *scene, const Camera &camera, int x, int y, int width, int height) const
        {
            if (width <= 0 || height <= 0)
                return;
            glViewport(x, y, width, height);
            glEnable(GL_SCISSOR_TEST);
            glScissor(x, y, width, height);
            glEnable(GL_MULTISAMPLE);

            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            background_.use();
            glBindVertexArray(backgroundArray_);
            glDrawArrays(GL_TRIANGLES, 0, 3);

            glEnable(GL_DEPTH_TEST);
            glClear(GL_DEPTH_BUFFER_BIT);
            const auto viewProjection =
                multiply(camera.projection(static_cast<float>(width) / static_cast<float>(height)), camera.view());

            Vec3 lo{}, hi{};
            if (scene && scene->bounds(lo, hi))
            {
                drawGrid(viewProjection, lo, hi);
                drawModel(*scene, camera, viewProjection);
            }

            glBindVertexArray(0);
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
        }

    private:
        static constexpr int kGridHalf = 10;

        void drawGrid(const Mat4 &viewProjection, Vec3 lo, Vec3 hi) const
        {
            // шаг сетки — круглое число (1, 10, 100...) под размер модели
            const float size = (std::max)({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 0.001f});
            const float step = std::pow(10.0f, std::ceil(std::log10(size / kGridHalf)));
            grid_.use();
            grid_.set("uViewProjection", viewProjection);
            grid_.set("uScale", step * kGridHalf);
            grid_.set("uOrigin", Vec3{std::round((lo.x + hi.x) / 2 / step) * step,
                                      std::round((lo.y + hi.y) / 2 / step) * step, lo.z});
            glBindVertexArray(gridArray_);
            glDrawArrays(GL_LINES, 0, gridVertexCount_);
        }

        void drawModel(const ModelScene &scene, const Camera &camera, const Mat4 &viewProjection) const
        {
            const Vec3 toEye = normalize(camera.eye() - camera.target);
            const Vec3 right = normalize(cross(Vec3{0, 0, 1}, toEye));
            const Vec3 above = cross(toEye, right);

            model_.use();
            model_.set("uViewProjection", viewProjection);
            model_.set("uLightDirection", normalize(toEye + right * 0.5f + above * 0.7f));
            model_.set("uDiffuse", 0);
            model_.set("uEmissive", 1);
            glFrontFace(GL_CW); // в игре треугольники обходятся по часовой стрелке

            for (const auto &part : scene.parts)
            {
                if (!part.visible)
                    continue;
                for (const auto &range : part.ranges)
                {
                    const SceneMaterial *material = range.material ? &scene.materials[*range.material] : nullptr;
                    if (material && material->doubleSided)
                        glDisable(GL_CULL_FACE);
                    else
                        glEnable(GL_CULL_FACE);
                    bind(scene, material ? material->diffuse : std::nullopt, 0, "uHasDiffuse");
                    bind(scene, material ? material->emissive : std::nullopt, 1, "uHasEmissive");
                    part.mesh.draw(range.indexStart, range.indexCount);
                }
            }
            glFrontFace(GL_CCW);
            glActiveTexture(GL_TEXTURE0);
        }

        void bind(const ModelScene &scene, std::optional<std::size_t> texture, int unit, const char *flag) const
        {
            model_.set(flag, texture ? 1 : 0);
            if (!texture)
                return;
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
            glBindTexture(GL_TEXTURE_2D, scene.textures[*texture].texture.id());
        }

        Shader background_{
            R"(#version 330 core
layout(location = 0) in vec2 aPosition;
out float vHeight;
void main()
{
    vHeight = aPosition.y * 0.5 + 0.5;
    gl_Position = vec4(aPosition, 0.0, 1.0);
})",
            R"(#version 330 core
in float vHeight;
out vec4 outColor;
void main()
{
    outColor = vec4(mix(vec3(0.075, 0.078, 0.095), vec3(0.185, 0.195, 0.235), clamp(vHeight, 0.0, 1.0)), 1.0);
})"};

        Shader grid_{
            R"(#version 330 core
layout(location = 0) in vec3 aPosition;
uniform mat4 uViewProjection;
uniform float uScale;
uniform vec3 uOrigin;
out float vEdge;
void main()
{
    vEdge = max(abs(aPosition.x), abs(aPosition.y));
    gl_Position = uViewProjection * vec4(aPosition * uScale + uOrigin, 1.0);
})",
            R"(#version 330 core
in float vEdge;
out vec4 outColor;
void main()
{
    // к краям сетка растворяется в фоне
    outColor = vec4(mix(vec3(0.30, 0.31, 0.37), vec3(0.13, 0.135, 0.16), smoothstep(0.3, 1.0, vEdge)), 1.0);
})"};

        Shader model_{
            R"(#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProjection;
out vec3 vNormal;
out vec2 vUv;
void main()
{
    vNormal = aNormal;
    vUv = aUv;
    gl_Position = uViewProjection * vec4(aPosition, 1.0);
})",
            R"(#version 330 core
in vec3 vNormal;
in vec2 vUv;
uniform sampler2D uDiffuse;
uniform sampler2D uEmissive;
uniform int uHasDiffuse;
uniform int uHasEmissive;
uniform vec3 uLightDirection;
out vec4 outColor;
void main()
{
    vec4 base = uHasDiffuse == 1 ? texture(uDiffuse, vUv) : vec4(0.62, 0.63, 0.66, 1.0);
    if (base.a < 0.5)
        discard; // альфа цвета вырезает дырки: волосы, рваная ткань

    vec3 normal = normalize(vNormal);
    if (!gl_FrontFacing)
        normal = -normal;
    float light = max(dot(normal, uLightDirection), 0.0);
    vec3 ambient = mix(vec3(0.34, 0.33, 0.38), vec3(0.50, 0.52, 0.58), normal.z * 0.5 + 0.5);
    vec3 color = base.rgb * (ambient + vec3(0.80, 0.77, 0.72) * light);
    if (uHasEmissive == 1)
        color += texture(uEmissive, vUv).rgb;
    outColor = vec4(color, 1.0);
})"};

        GLuint backgroundArray_ = 0;
        GLuint backgroundBuffer_ = 0;
        GLuint gridArray_ = 0;
        GLuint gridBuffer_ = 0;
        GLsizei gridVertexCount_ = 0;
    };
} // namespace viewer
