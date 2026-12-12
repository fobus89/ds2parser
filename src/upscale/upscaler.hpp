#pragma once

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "request.hpp"

extern char **environ;

namespace upscale
{
    // Запуск апскейлера текстур — готовой программы realesrgan-ncnn-vulkan (Real-ESRGAN).
    // Программа работает отдельным процессом: окно не замирает, потоки не нужны.
    //
    //   upscale::Upscaler upscaler{"tools/realesrgan-ncnn-vulkan", "tools/models"};
    //   upscaler.start({.input = "in", .output = "out"});
    //   while (upscaler.running()) { ... }            // спрашивать раз в кадр, не блокирует
    //   if (upscaler.exitCode() != 0) показать upscaler.outputTail();
    //
    // Что вызывается:
    //   realesrgan-ncnn-vulkan -i <input> -o <output> -n <model> -s <scale> -m <models> -f png -v
    // Программа считает только на видеокарте (Vulkan; на Маке — через встроенный MoltenVK поверх Metal),
    // режима «на процессоре» у неё нет. Альфа-канал она растягивает отдельно, обычной интерполяцией.
    // Картинки на выходе — PNG по 8 бит, RGB или RGBA, как на входе (читаются texture::decodePng).
    //
    // Код выхода 0 ещё не значит, что обработаны все файлы: картинку, которую не удалось прочитать,
    // программа пропускает молча. Поэтому после запуска надо проверить, что файлы на выходе есть.
    class Upscaler
    {
    public:
        // program — исполняемый файл; models — папка с моделями (*.param и *.bin).
        // В пути к моделям должно быть слово "models": иначе программа отказывается работать.
        Upscaler(std::filesystem::path program, std::filesystem::path models)
            : program_{std::move(program)}, models_{std::move(models)}
        {
        }

        ~Upscaler() { cancel(); }

        Upscaler(const Upscaler &) = delete;
        Upscaler &operator=(const Upscaler &) = delete;

        // почему запуск невозможен; пусто — всё на месте
        [[nodiscard]] std::string problem(const Request &request) const
        {
            std::error_code ignored;
            if (!std::filesystem::is_regular_file(program_, ignored) || access(program_.c_str(), X_OK) != 0)
                return "нет программы апскейлера: " + program_.string();
            if (models_.string().find("models") == std::string::npos)
                return "в пути к моделям должно быть слово models: " + models_.string();
            const auto file = modelFile(request);
            for (const char *extension : {".param", ".bin"})
                if (!std::filesystem::is_regular_file(models_ / (file + extension), ignored))
                    return "нет файла модели: " + (models_ / (file + extension)).string();
            if (request.model.find("x4plus") != std::string::npos && request.scale != 4)
                return "модель " + request.model + " умеет только масштаб 4";
            if (!std::filesystem::is_directory(request.input, ignored))
                return "нет папки с картинками: " + request.input.string();
            if (!std::filesystem::is_directory(request.output, ignored))
                return "нет папки для результата: " + request.output.string();
            return {};
        }

        // Запустить программу. Бросает исключение, если запуск невозможен или прошлый ещё идёт.
        void start(const Request &request)
        {
            if (running())
                throw std::runtime_error("апскейлер уже работает");
            if (const auto reason = problem(request); !reason.empty())
                throw std::runtime_error(reason);

            const auto scale = std::to_string(request.scale);
            std::vector<std::string> arguments{program_.string(), "-i", request.input.string(), "-o",
                                               request.output.string(), "-n", request.model, "-s", scale,
                                               "-m", models_.string(), "-f", "png", "-v"};
            std::vector<char *> argv;
            for (auto &argument : arguments)
                argv.push_back(argument.data());
            argv.push_back(nullptr);

            // весь вывод программы (она пишет в stderr) идёт в трубу; читаем её без ожидания
            int ends[2]{};
            if (pipe(ends) != 0)
                throw std::runtime_error(std::string("апскейлер: труба не создана: ") + std::strerror(errno));
            for (const int end : ends)
                fcntl(end, F_SETFD, FD_CLOEXEC); // у программы останутся только её stdout и stderr
            fcntl(ends[0], F_SETFL, O_NONBLOCK);

            posix_spawn_file_actions_t actions;
            posix_spawn_file_actions_init(&actions);
            posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
            posix_spawn_file_actions_adddup2(&actions, ends[1], STDERR_FILENO);
            pid_t child = 0;
            const int error = posix_spawn(&child, program_.c_str(), &actions, nullptr, argv.data(), environ);
            posix_spawn_file_actions_destroy(&actions);
            close(ends[1]);
            if (error != 0)
            {
                close(ends[0]);
                throw std::runtime_error(std::string("апскейлер не запустился: ") + std::strerror(error));
            }

            child_ = child;
            output_ = ends[0];
            exitCode_.reset();
            tail_.clear();
            lineStart_ = true;
            filesDone_ = 0;
        }

        // Идёт ли работа. Не ждёт: забирает накопившийся вывод и проверяет, жив ли процесс.
        [[nodiscard]] bool running()
        {
            if (child_ <= 0)
                return false;
            drain();
            int status = 0;
            const pid_t done = waitpid(child_, &status, WNOHANG);
            if (done == 0 || (done < 0 && errno == EINTR))
                return true;
            drain(); // то, что программа успела написать перед выходом
            finish(done < 0 ? -1 : status);
            return false;
        }

        // Остановить программу, если она работает. Недописанные файлы остаются в папке результата.
        void cancel()
        {
            if (child_ <= 0)
                return;
            kill(child_, SIGTERM);
            int status = 0;
            while (waitpid(child_, &status, 0) < 0 && errno == EINTR)
            {
            }
            drain();
            finish(status);
        }

        // Код выхода последнего запуска: 0 — программа отработала; 128 + номер сигнала, если её прервали.
        // Пусто — ещё работает или не запускалась.
        [[nodiscard]] std::optional<int> exitCode() const noexcept { return exitCode_; }

        // сколько картинок уже готово (по строкам "... done" в выводе программы)
        [[nodiscard]] std::size_t filesDone() const noexcept { return filesDone_; }

        // конец вывода программы (до kTailBytes байт) — показать, если что-то пошло не так
        [[nodiscard]] const std::string &outputTail() const noexcept { return tail_; }

    private:
        static constexpr std::size_t kTailBytes = 4096;
        static constexpr std::string_view kDoneMark = " done";

        // имя файлов модели без расширения: у realesr-animevideov3 на каждый масштаб свой файл
        [[nodiscard]] static std::string modelFile(const Request &request)
        {
            return request.model == "realesr-animevideov3" ? request.model + "-x" + std::to_string(request.scale)
                                                           : request.model;
        }

        // забрать из трубы всё, что накопилось
        void drain()
        {
            if (output_ < 0)
                return;
            char buffer[4096];
            for (;;)
            {
                const auto count = read(output_, buffer, sizeof(buffer));
                if (count > 0)
                    take({buffer, static_cast<std::size_t>(count)});
                else if (count == 0 || (errno != EINTR)) // 0 — труба закрыта; EAGAIN — пока пусто
                    return;
            }
        }

        // добавить вывод в хвост и посчитать законченные строки "... done"
        void take(std::string_view text)
        {
            for (const char c : text)
            {
                if (c == '\n')
                {
                    if (std::string_view{tail_}.substr(lineBegin()).ends_with(kDoneMark))
                        ++filesDone_;
                    lineStart_ = true;
                }
                else if (lineStart_)
                {
                    lineStartOffset_ = tail_.size();
                    lineStart_ = false;
                }
                tail_.push_back(c);
            }
            if (tail_.size() > kTailBytes * 2) // обрезаем редко, чтобы не двигать строку на каждом байте
            {
                const auto cut = tail_.size() - kTailBytes;
                tail_.erase(0, cut);
                lineStartOffset_ = lineStartOffset_ > cut ? lineStartOffset_ - cut : 0;
            }
        }

        [[nodiscard]] std::size_t lineBegin() const noexcept { return lineStart_ ? tail_.size() : lineStartOffset_; }

        void finish(int status)
        {
            exitCode_ = status < 0 ? -1 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            close(output_);
            output_ = -1;
            child_ = 0;
        }

        std::filesystem::path program_;
        std::filesystem::path models_;
        pid_t child_ = 0;  // 0 — программа не запущена
        int output_ = -1;  // читающий конец трубы с выводом программы
        std::optional<int> exitCode_;
        std::string tail_;
        std::size_t lineStartOffset_ = 0; // где в tail_ началась текущая строка
        bool lineStart_ = true;           // следующий символ начнёт новую строку
        std::size_t filesDone_ = 0;
    };
} // namespace upscale
