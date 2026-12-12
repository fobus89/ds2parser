#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "json_text.hpp"
#include "json_value.hpp"
#include "model_exporter.hpp"
#include "tool.hpp"
#include "tool_context.hpp"

namespace mcp
{
    // Инструмент выгрузки: модель или комната целиком в файл .glb.
    class ExportTools
    {
    public:
        explicit ExportTools(ToolContext &context) : context_{context} {}

        [[nodiscard]] std::vector<Tool> tools()
        {
            return {
                {"export_glb",
                 "Модель, комната или локация целиком в файл .glb (открывается в Blender). Повторы не дублируются: "
                 "одинаковый меш и одинаковая текстура пишутся один раз. Для комнаты можно выгрузить и соседние.",
                 R"({"type":"object","required":["name"],"properties":{"name":{"type":"string","description":"имя модели или комнаты из search"},"neighbours":{"type":"boolean","description":"комнату — вместе с соседними, в один файл"}}})",
                 [this](const JsonValue &a) { return exportGlb(a); }},
            };
        }

    private:
        ToolResult exportGlb(const JsonValue &arguments) const
        {
            const auto &entry = context_.entry(arguments.string("name"));
            const bool isArea = entry.kind == catalog::Entry::Kind::Area;
            auto around = context_.cat.rooms(entry); // у локации это все её комнаты
            if (!isArea && arguments.flag("neighbours") && context_.links)
                for (const auto &room : context_.links->neighbours(entry.name))
                    for (const auto *other : context_.cat.search(room))
                        if (other->kind == catalog::Entry::Kind::Room && other->name == room)
                            around.push_back(other);

            std::filesystem::create_directories(context_.paths.exportDir);
            const auto path =
                context_.paths.exportDir / (entry.name + (around.empty() || isArea ? "" : "_region") + ".glb");
            const auto result = gltf::ModelExporter{context_.cat, context_.media, context_.objects ? &*context_.objects : nullptr,
                                                         context_.ground ? &*context_.ground : nullptr}
                                   .exportModel(entry, path, {}, around);

            std::vector<std::string> warnings;
            for (std::size_t i = 0; i < result.warnings.size() && i < kWarningsShown; ++i)
                warnings.push_back(quote(result.warnings[i]));
            return {JsonObject{}
                        .add("file", path.string())
                        .add("megabytes", static_cast<double>(result.fileBytes) / (1024.0 * 1024.0))
                        .add("rooms", around.size() + (isArea ? 0 : 1))
                        .add("nodes", result.parts)
                        .add("meshes", result.meshes)
                        .add("vertices", result.vertices)
                        .add("triangles", result.triangles)
                        .add("textures", result.textures)
                        .add("warnings", result.warnings.size())
                        .raw("warning_examples", jsonArray(warnings))
                        .text(),
                    {}, false};
        }

        static constexpr std::size_t kWarningsShown = 10;

        ToolContext &context_;
    };
} // namespace mcp
