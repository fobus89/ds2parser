#pragma once

#include <functional>
#include <string>

#include "json_value.hpp"
#include "tool_result.hpp"

namespace mcp
{
    // Инструмент сервера: как называется, что делает, какие аргументы ждёт и чем отвечает.
    struct Tool
    {
        std::string name;
        std::string description; // читает модель, когда решает, каким инструментом воспользоваться
        std::string inputSchema; // JSON Schema аргументов, готовым текстом
        std::function<ToolResult(const JsonValue &arguments)> run;
    };
} // namespace mcp
