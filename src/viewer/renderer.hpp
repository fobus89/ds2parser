#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "camera.hpp"
#include "gl.hpp"
#include "math.hpp"
#include "model_scene.hpp"
#include "render_options.hpp"
#include "shader.hpp"

namespace viewer
{
    // Рисует 3D-окно: фон, сетку пола и модель.
    // Освещение — три источника, привязанных к камере, карты нормалей и блеска (см. шейдер модели).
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

            // матрицы костей: строка текстуры — одна матрица, четыре точки — её столбцы
            glGenTextures(1, &palette_);
            glBindTexture(GL_TEXTURE_2D, palette_);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4, kMaxMatrices, 0, GL_RGBA, GL_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glBindTexture(GL_TEXTURE_2D, 0);
        }

        ~Renderer()
        {
            glDeleteBuffers(1, &backgroundBuffer_);
            glDeleteVertexArrays(1, &backgroundArray_);
            glDeleteBuffers(1, &gridBuffer_);
            glDeleteVertexArrays(1, &gridArray_);
            glDeleteTextures(1, &palette_);
        }

        Renderer(const Renderer &) = delete;
        Renderer &operator=(const Renderer &) = delete;

        // x, y, width, height — прямоугольник 3D-окна в пикселях, y от нижнего края (как в OpenGL)
        void draw(const ModelScene *scene, const Camera &camera, const RenderOptions &options, int x, int y, int width,
                  int height) const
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
                drawModel(*scene, camera, options, viewProjection);
            }

            glBindVertexArray(0);
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
        }

    private:
        static constexpr int kGridHalf = 10;
        static constexpr int kMaxMatrices = 256; // номер кости в вершине — один байт
        // номера текстурных блоков шейдера модели
        static constexpr int kDiffuseUnit = 0, kEmissiveUnit = 1, kPaletteUnit = 2, kNormalUnit = 3, kSpecularUnit = 4;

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

        // Свет привязан к камере: основной — сверху и сбоку от неё, заполняющий — с другого бока,
        // контровой — из-за модели (обводит силуэт). Поэтому модель освещена с любой стороны.
        void drawModel(const ModelScene &scene, const Camera &camera, const RenderOptions &options,
                       const Mat4 &viewProjection) const
        {
            const Vec3 toEye = normalize(camera.eye() - camera.target);
            const Vec3 right = normalize(cross(Vec3{0, 0, 1}, toEye));
            const Vec3 above = cross(toEye, right);

            model_.use();
            model_.set("uViewProjection", viewProjection);
            model_.set("uEye", camera.eye());
            model_.set("uKeyLight", normalize(toEye * 0.55f + right * 0.6f + above * 0.6f));
            model_.set("uFillLight", normalize(toEye * 0.5f - right * 0.8f + above * 0.1f));
            model_.set("uRimLight", normalize(toEye * -0.8f - right * 0.3f + above * 0.5f));
            model_.set("uDiffuse", kDiffuseUnit);
            model_.set("uEmissive", kEmissiveUnit);
            model_.set("uPalette", kPaletteUnit);
            model_.set("uNormalMap", kNormalUnit);
            model_.set("uSpecularMap", kSpecularUnit);
            glFrontFace(GL_CW); // в игре треугольники обходятся по часовой стрелке
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kPaletteUnit));
            glBindTexture(GL_TEXTURE_2D, palette_);

            const SceneMaterial *bound = nullptr; // материал, чьи текстуры и множители уже выставлены
            for (const auto &part : scene.parts)
            {
                // статичная часть не двигается, поэтому её коробку можно сверить с кадром и не рисовать то, что за ним
                if (!part.visible || (!part.skinned && outside(viewProjection, part.boundsMin, part.boundsMax)))
                    continue;
                place(part);
                for (const auto &range : part.ranges)
                {
                    static const SceneMaterial kPlain; // у куска нет материала — серый без карт
                    const auto &material = range.material ? scene.materials[*range.material] : kPlain;
                    if (&material != bound) // соседние куски часто с одним материалом: не выставляем его заново
                    {
                        bound = &material;
                        if (material.doubleSided)
                            glDisable(GL_CULL_FACE);
                        else
                            glEnable(GL_CULL_FACE);
                        bind(scene, material.diffuse, kDiffuseUnit, "uHasDiffuse");
                        bind(scene, material.emissive, kEmissiveUnit, "uHasEmissive");
                        bind(scene, options.normalMaps ? material.normal : std::nullopt, kNormalUnit, "uHasNormalMap");
                        bind(scene, options.specular ? material.specular : std::nullopt, kSpecularUnit, "uHasSpecularMap");
                        model_.set("uOpaque", material.opaque ? 1 : 0);
                        model_.set("uSpecularColor", material.specularColor);
                        model_.set("uEmissiveColor", material.emissiveColor);
                    }
                    scene.meshes[part.mesh].draw(range.indexStart, range.indexCount);
                }
            }
            glFrontFace(GL_CCW);
            glActiveTexture(GL_TEXTURE0);
        }

        // Как часть ставится на место (uPlaced):
        //   0 — как записана (узел или кости не нашлись);
        //   1 — кости: матрицы уходят в текстуру uPalette;
        //   2 — одна матрица узла в uModel: так стоит всё в комнатах, и текстуру ради этого не трогаем.
        void place(const ScenePart &part) const
        {
            const auto matrices = part.placement.matrices();
            if (matrices.empty())
                model_.set("uPlaced", 0);
            else if (!part.skinned)
            {
                model_.set("uPlaced", 2);
                model_.set("uModel", matrices.front());
            }
            else
            {
                model_.set("uPlaced", 1);
                glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kPaletteUnit));
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4,
                                static_cast<GLsizei>((std::min)(matrices.size(), std::size_t{kMaxMatrices})), GL_RGBA,
                                GL_FLOAT, matrices.data());
            }
        }

        // коробка целиком за одной из границ кадра — рисовать её незачем
        [[nodiscard]] static bool outside(const Mat4 &viewProjection, Vec3 lo, Vec3 hi) noexcept
        {
            int behind[6] = {}; // сколько углов за каждой из шести границ
            for (int corner = 0; corner < 8; ++corner)
            {
                const float x = corner & 1 ? hi.x : lo.x, y = corner & 2 ? hi.y : lo.y, z = corner & 4 ? hi.z : lo.z;
                const auto &m = viewProjection;
                const float cx = m[0] * x + m[4] * y + m[8] * z + m[12], cy = m[1] * x + m[5] * y + m[9] * z + m[13];
                const float cz = m[2] * x + m[6] * y + m[10] * z + m[14], cw = m[3] * x + m[7] * y + m[11] * z + m[15];
                behind[0] += cx < -cw;
                behind[1] += cx > cw;
                behind[2] += cy < -cw;
                behind[3] += cy > cw;
                behind[4] += cz < -cw;
                behind[5] += cz > cw;
            }
            return std::ranges::any_of(behind, [](int count) { return count == 8; });
        }

        void bind(const ModelScene &scene, std::optional<std::size_t> texture, int unit, const char *flag) const
        {
            model_.set(flag, texture ? 1 : 0);
            if (!texture)
                return;
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
            glBindTexture(GL_TEXTURE_2D, scene.textures[*texture].shown(scene.enhanced).id());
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

        // Шейдер модели.
        // Вершины: кости (сумма вес × матрица из текстуры uPalette) ставят точку, нормаль и касательную на место.
        // Точки: свет считается в линейном пространстве (цвета текстур переводятся из sRGB и обратно).
        //   нормаль   — из карты нормалей: её R, G, B — доли касательной, битангенты и нормали вершины;
        //               битангента = касательная × нормаль × знак (w касательной) — смотрит туда, где растёт v,
        //               то есть вниз по картинке, как принято в DirectX. Знак проверен по нарисованному свету:
        //               в текстурах он запечён сверху, и с этим знаком светлые места совпадают с рельефом,
        //               повёрнутым вверх (Смерть, Despair, Писец, Архонт); с обратным — наоборот.
        //   рассеяние — три источника и свет неба/земли
        //   блик      — по Блинну — Фонгу: цвет из карты блеска, ширина — из её альфы (чем больше, тем уже)
        //   свечение  — карта свечения × её множитель, поверх света
        Shader model_{
            R"(#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in vec4 aWeights;
layout(location = 4) in ivec4 aJoints;
layout(location = 5) in vec4 aTangent;
uniform mat4 uViewProjection;
uniform sampler2D uPalette;
uniform mat4 uModel;
uniform int uPlaced;
out vec3 vPosition;
out vec3 vNormal;
out vec4 vTangent;
out vec2 vUv;

mat4 bone(int index)
{
    return mat4(texelFetch(uPalette, ivec2(0, index), 0), texelFetch(uPalette, ivec2(1, index), 0),
                texelFetch(uPalette, ivec2(2, index), 0), texelFetch(uPalette, ivec2(3, index), 0));
}

void main()
{
    vec3 position = aPosition;
    vec3 normal = aNormal;
    vec3 tangent = aTangent.xyz;
    float total = aWeights.x + aWeights.y + aWeights.z + aWeights.w;
    if (uPlaced == 2) // статичная часть: одна матрица узла
    {
        position = (uModel * vec4(aPosition, 1.0)).xyz;
        normal = mat3(uModel) * aNormal;
        tangent = mat3(uModel) * aTangent.xyz;
    }
    else if (uPlaced == 1 && total >= 0.5) // кости; вершина без весов остаётся как записана
    {
        mat4 skin = aWeights.x * bone(aJoints.x) + aWeights.y * bone(aJoints.y) +
                    aWeights.z * bone(aJoints.z) + aWeights.w * bone(aJoints.w);
        position = (skin * vec4(aPosition, 1.0)).xyz / total;
        normal = mat3(skin) * aNormal;
        tangent = mat3(skin) * aTangent.xyz;
    }
    vPosition = position;
    vNormal = normal;
    vTangent = vec4(tangent, aTangent.w);
    vUv = aUv;
    gl_Position = uViewProjection * vec4(position, 1.0);
})",
            R"(#version 330 core
in vec3 vPosition;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUv;
uniform sampler2D uDiffuse;
uniform sampler2D uEmissive;
uniform sampler2D uNormalMap;
uniform sampler2D uSpecularMap;
uniform int uHasDiffuse;
uniform int uOpaque;
uniform int uHasEmissive;
uniform int uHasNormalMap;
uniform int uHasSpecularMap;
uniform vec3 uSpecularColor;
uniform vec3 uEmissiveColor;
uniform vec3 uEye;
uniform vec3 uKeyLight;
uniform vec3 uFillLight;
uniform vec3 uRimLight;
out vec4 outColor;

const vec3 kKeyColor = vec3(1.00, 0.95, 0.88) * 2.4;
const vec3 kFillColor = vec3(0.55, 0.65, 0.85) * 0.55;
const vec3 kRimColor = vec3(0.70, 0.80, 1.00) * 1.3;
const vec3 kSky = vec3(0.30, 0.33, 0.40);
const vec3 kGround = vec3(0.16, 0.14, 0.13);

vec3 toLinear(vec3 color) { return pow(color, vec3(2.2)); }

// блик одного источника: power — насколько он узкий
float highlight(vec3 normal, vec3 toEye, vec3 light, float power)
{
    float facing = max(dot(normal, light), 0.0);
    vec3 halfway = normalize(light + toEye);
    return facing * pow(max(dot(normal, halfway), 0.0), power) * (power + 8.0) / 25.0;
}

void main()
{
    vec4 base = uHasDiffuse == 1 ? texture(uDiffuse, vUv) : vec4(0.62, 0.63, 0.66, 1.0);
    if (uOpaque == 0 && base.a < 0.5)
        discard; // альфа цвета вырезает дырки: волосы, рваная ткань (у земли в альфе свечение — её не режем)
    vec3 albedo = toLinear(base.rgb);

    vec3 normal = normalize(vNormal);
    if (uHasNormalMap == 1 && dot(vTangent.xyz, vTangent.xyz) > 1e-6)
    {
        vec3 tangent = normalize(vTangent.xyz - normal * dot(normal, vTangent.xyz));
        vec3 bitangent = cross(tangent, normal) * vTangent.w;
        vec3 bump = texture(uNormalMap, vUv).xyz * 2.0 - 1.0;
        normal = normalize(tangent * bump.x + bitangent * bump.y + normal * bump.z);
    }
    if (!gl_FrontFacing)
        normal = -normal;
    vec3 toEye = normalize(uEye - vPosition);

    vec3 light = mix(kGround, kSky, normal.z * 0.5 + 0.5);
    light += kKeyColor * max(dot(normal, uKeyLight), 0.0);
    light += kFillColor * max(dot(normal, uFillLight), 0.0);
    light += kRimColor * max(dot(normal, uRimLight), 0.0) * pow(1.0 - max(dot(normal, toEye), 0.0), 2.0);
    vec3 color = albedo * light;

    if (uHasSpecularMap == 1)
    {
        vec4 gloss = texture(uSpecularMap, vUv);
        float power = mix(6.0, 96.0, gloss.a);
        vec3 shine = kKeyColor * highlight(normal, toEye, uKeyLight, power) +
                     kRimColor * highlight(normal, toEye, uRimLight, power) * 0.6;
        color += toLinear(gloss.rgb) * uSpecularColor * shine;
    }
    if (uHasEmissive == 1)
        color += toLinear(texture(uEmissive, vUv).rgb) * uEmissiveColor;

    color = color / (1.0 + color * 0.35);        // мягко прижать пересвет
    outColor = vec4(pow(color, vec3(1.0 / 2.2)), 1.0);
})"};

        GLuint backgroundArray_ = 0;
        GLuint backgroundBuffer_ = 0;
        GLuint gridArray_ = 0;
        GLuint gridBuffer_ = 0;
        GLsizei gridVertexCount_ = 0;
        GLuint palette_ = 0;
    };
} // namespace viewer
