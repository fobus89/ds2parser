#pragma once

#include <exception>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "catalog_tools.hpp"
#include "data_paths.hpp"
#include "export_tools.hpp"
#include "json_parser.hpp"
#include "json_text.hpp"
#include "json_value.hpp"
#include "resource_tools.hpp"
#include "tool.hpp"
#include "tool_context.hpp"

namespace mcp
{
    // Сервер MCP: наш слой запросов как инструменты, которые вызывает Claude.
    //
    //   ds2parser --mcp        // запускает клиент (Claude Code): см. .mcp.json в корне проекта
    //
    // Разговор идёт через стандартный ввод и вывод: одна строка — одно сообщение JSON-RPC 2.0.
    //   initialize                 → версия протокола, имя сервера, «умею инструменты»
    //   notifications/initialized  → без ответа (у уведомлений нет id)
    //   tools/list                 → список инструментов с описаниями и схемами аргументов
    //   tools/call                 → ответ инструмента: текст (JSON) и, у texture, картинка
    //   ping                       → пустой ответ
    // На незнакомый метод отвечаем ошибкой -32601: клиент новой версии протокола по ней понимает,
    // что перед ним сервер с классическим рукопожатием, и переходит на initialize.
    // В стандартный вывод пишутся только ответы; всё остальное — в stderr.
    class Server
    {
    public:
        explicit Server(const DataPaths &paths)
            : context_{paths}, catalogTools_{context_}, resourceTools_{context_}, exportTools_{context_}
        {
            for (auto group : {catalogTools_.tools(), resourceTools_.tools(), exportTools_.tools()})
                for (auto &tool : group)
                    tools_.push_back(std::move(tool));
        }

        Server(const Server &) = delete; // инструменты держат указатели на свои группы
        Server &operator=(const Server &) = delete;

        // читает запросы, пока клиент не закроет ввод
        void run()
        {
            std::string line;
            while (std::getline(std::cin, line))
            {
                if (line.find_first_not_of(" \t\r") == std::string::npos)
                    continue;
                const auto reply = answer(line);
                if (!reply.empty())
                    std::cout << reply << '\n' << std::flush;
            }
        }

        // ответ на одно сообщение; пустая строка — отвечать не нужно (уведомление)
        [[nodiscard]] std::string answer(std::string_view message)
        {
            JsonValue request;
            try
            {
                request = parseJson(message);
            }
            catch (const std::exception &ex)
            {
                return error("null", kParseError, ex.what());
            }
            const auto &idValue = request["id"];
            if (idValue.isNull())
                return {}; // уведомление
            const auto id = idValue.isString() ? quote(idValue.text) : idValue.raw;
            const auto method = request.string("method");

            if (method == "initialize")
            {
                // версию возвращаем ту, что назвал клиент: из протокола нужны только инструменты
                const auto version = request["params"].string("protocolVersion", kProtocolVersion);
                return result(id, JsonObject{}
                                      .add("protocolVersion", version)
                                      .raw("capabilities", R"({"tools":{}})")
                                      .raw("serverInfo", R"({"name":"ds2parser","version":"1.0"})")
                                      .text());
            }
            if (method == "ping")
                return result(id, "{}");
            if (method == "tools/list")
                return result(id, JsonObject{}.raw("tools", toolList()).text());
            if (method == "tools/call")
                return result(id, call(request["params"]));
            return error(id, kMethodNotFound, "неизвестный метод " + method);
        }

    private:
        static constexpr std::string_view kProtocolVersion = "2025-06-18";
        static constexpr int kParseError = -32700, kMethodNotFound = -32601;

        static std::string result(std::string_view id, std::string_view body)
        {
            return std::format(R"({{"jsonrpc":"2.0","id":{},"result":{}}})", id, body);
        }

        static std::string error(std::string_view id, int code, std::string_view text)
        {
            return std::format(R"({{"jsonrpc":"2.0","id":{},"error":{{"code":{},"message":{}}}}})", id, code, quote(text));
        }

        [[nodiscard]] std::string toolList() const
        {
            std::vector<std::string> rows;
            for (const auto &tool : tools_)
                rows.push_back(JsonObject{}
                                   .add("name", tool.name)
                                   .add("description", tool.description)
                                   .raw("inputSchema", tool.inputSchema)
                                   .text());
            return jsonArray(rows);
        }

        // Вызов инструмента. Ошибка инструмента — это обычный ответ с isError: модель её прочитает и поправится.
        [[nodiscard]] std::string call(const JsonValue &params)
        {
            ToolResult outcome{"нет инструмента " + params.string("name"), {}, true};
            for (const auto &tool : tools_)
                if (tool.name == params.string("name"))
                {
                    try
                    {
                        outcome = tool.run(params["arguments"]);
                    }
                    catch (const std::exception &ex)
                    {
                        outcome = {ex.what(), {}, true};
                    }
                    context_.media.releasePackages(); // распакованное живёт один вызов
                    break;
                }

            std::vector<std::string> content{JsonObject{}.add("type", "text").add("text", outcome.text).text()};
            if (!outcome.imagePng.empty())
                content.push_back(
                    JsonObject{}.add("type", "image").add("data", outcome.imagePng).add("mimeType", "image/png").text());
            return JsonObject{}.raw("content", jsonArray(content)).add("isError", outcome.isError).text();
        }

        ToolContext context_;
        CatalogTools catalogTools_;   // группы инструментов живут столько же, сколько сервер:
        ResourceTools resourceTools_; // их функции вызываются из tools_
        ExportTools exportTools_;
        std::vector<Tool> tools_;
    };
} // namespace mcp
