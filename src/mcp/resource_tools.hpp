#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "base64.hpp"
#include "bod_document.hpp"
#include "clip.hpp"
#include "dds_decoder.hpp"
#include "dds_header.hpp"
#include "downscale.hpp"
#include "file_reader.hpp"
#include "json_text.hpp"
#include "json_value.hpp"
#include "material.hpp"
#include "png_encoder.hpp"
#include "tool.hpp"
#include "tool_context.hpp"

namespace mcp
{
    // Инструменты, которые отдают один ресурс по идентификатору из resources: текстуру, материал, клип.
    class ResourceTools
    {
    public:
        explicit ResourceTools(ToolContext &context) : context_{context} {}

        [[nodiscard]] std::vector<Tool> tools()
        {
            static constexpr const char *kIdSchema =
                R"({"type":"object","required":["id"],"properties":{"id":{"type":"string","description":"идентификатор ресурса из resources, вида «пакет#номер»"}}})";
            return {
                {"texture",
                 "Одна текстура как картинка: сохраняет её в PNG в папку экспорта и показывает уменьшенную копию. "
                 "В ответе — путь к файлу, размер и формат.",
                 kIdSchema, [this](const JsonValue &a) { return texture(a.string("id")); }},
                {"material",
                 "Один материал: шейдер, текстуры по параметрам (DiffuseMap1, NormalMap1...) и числовые параметры.",
                 kIdSchema, [this](const JsonValue &a) { return material(a.string("id")); }},
                {"animation",
                 "Один клип анимации: имя, длина, частота кадров, число дорожек и ключей, имена костей.",
                 kIdSchema, [this](const JsonValue &a) { return animation(a.string("id")); }},
            };
        }

    private:
        static constexpr std::uint32_t kPreviewSide = 512; // больше — ответ с картинкой становится слишком тяжёлым
        static constexpr std::size_t kBonesShown = 40;

        ToolResult texture(const std::string &id) const
        {
            const auto resource = context_.resource(id);
            FileReader r{resource.data};
            const texture::DdsHeader header{r};
            const auto image = texture::decodeDds(resource.data);

            const auto folder = context_.paths.exportDir / "textures";
            std::filesystem::create_directories(folder);
            const auto path = folder / (resource.package->name + "_" + std::to_string(resource.entry->index) + ".png");
            const auto png = texture::encodePng(image);
            std::ofstream out{path, std::ios::binary};
            out.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
            if (!out)
                throw std::runtime_error("не удалось записать " + path.string());

            const auto preview = texture::encodePng(texture::fit(image, kPreviewSide));
            return {JsonObject{}
                        .add("id", id)
                        .add("file", path.string())
                        .add("width", std::size_t{image.width})
                        .add("height", std::size_t{image.height})
                        .add("format", header.compressed() ? header.fourCC : std::string{"RGBA"})
                        .add("has_alpha", image.hasAlpha)
                        .text(),
                    base64(preview), false};
        }

        ToolResult material(const std::string &id) const
        {
            const auto resource = context_.resource(id);
            FileReader r{resource.data};
            const material::Material parsed{obsp::bod::Document::parse(r)};

            JsonObject textures, vectors, floats;
            for (const auto &[parameter, name] : parsed.textures)
                textures.add(parameter, name);
            for (const auto &[parameter, v] : parsed.vectors)
                vectors.raw(parameter, std::format("[{},{},{},{}]", v[0], v[1], v[2], v[3]));
            for (const auto &[parameter, value] : parsed.floats)
                floats.add(parameter, static_cast<double>(value));
            return {JsonObject{}
                        .add("id", id)
                        .add("name", parsed.name)
                        .add("shader", parsed.shader)
                        .raw("textures", textures.text())
                        .raw("vectors", vectors.text())
                        .raw("floats", floats.text())
                        .text(),
                    {}, false};
        }

        ToolResult animation(const std::string &id) const
        {
            const auto resource = context_.resource(id);
            const anim::Clip clip{resource.data};
            std::size_t keys = 0;
            std::vector<std::string> bones; // кости, названные строкой; остальные названы хешем имени
            for (const auto &track : clip.tracks)
            {
                keys += track.rotations.size() + track.translations.size() + track.scales.size();
                if (!track.boneName.empty() && bones.size() < kBonesShown)
                    bones.push_back(quote(track.boneName));
            }
            return {JsonObject{}
                        .add("id", id)
                        .add("name", clip.name)
                        .add("frames", std::size_t{clip.header.frameCount})
                        .add("fps", std::size_t{clip.header.fps})
                        .add("seconds", static_cast<double>(clip.header.seconds()))
                        .add("tracks", clip.tracks.size())
                        .add("keys", keys)
                        .raw("named_bones", jsonArray(bones))
                        .text(),
                    {}, false};
        }

        ToolContext &context_;
    };
} // namespace mcp
