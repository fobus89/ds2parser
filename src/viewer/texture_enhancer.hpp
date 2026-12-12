#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "catalog.hpp"
#include "data_paths.hpp"
#include "dds_decoder.hpp"
#include "downscale.hpp"
#include "mapped_file.hpp"
#include "media.hpp"
#include "model_scene.hpp"
#include "png_decoder.hpp"
#include "png_encoder.hpp"
#include "resource_kind.hpp"
#include "upscaler.hpp"

namespace viewer
{
    // Улучшение текстур выбранной модели нейросетью Real-ESRGAN (галочка в правой панели).
    //
    //   enhancer.start(scene);     // поставили галочку
    //   enhancer.update(scene);    // каждый кадр окна: делает один небольшой шаг
    //   enhancer.cancel();         // сняли галочку посреди работы или выбрали другую модель
    //
    // Что происходит по шагам:
    //   1. Исходники: каждая текстура сцены достаётся из пакета, распаковывается из DDS и пишется
    //      в PNG в папку <кэш>/_in. Текстуры, уже лежащие в кэше, пропускаются.
    //   2. Счёт: над папкой запускается realesrgan-ncnn-vulkan (модель realesrgan-x4plus, ×4).
    //      Это отдельный процесс, окно при этом не замирает; считает видеокарта.
    //   3. Результат: каждая картинка из <кэш>/_out уменьшается вдвое, пока большая сторона больше
    //      kMaxSide (2048 → 8192 → 4096), сохраняется в кэш и загружается на видеокарту рядом с оригиналом.
    // Оригиналы остаются на видеокарте, поэтому галочка потом переключает вид мгновенно.
    // Улучшаются только цвет и свечение (SceneTexture::color): карты нормалей такая сеть портит.
    // Потоков нет: шаги 1 и 3 делают по одной текстуре за кадр, и окно на это время подтормаживает.
    class TextureEnhancer
    {
    public:
        TextureEnhancer(const DataPaths &paths, upak::Media &media)
            : media_{media}, cache_{paths.upscaleCache},
              upscaler_{paths.upscalerDir / kProgram, paths.upscalerDir / "models"}
        {
            std::error_code ignored;
            if (paths.upscalerDir.empty() || !std::filesystem::is_regular_file(paths.upscalerDir / kProgram, ignored))
                unavailable_ = "Программа Real-ESRGAN не найдена: её скачивает CMake при настройке сборки";
        }

        // есть ли программа апскейлера; если нет — status() говорит почему
        [[nodiscard]] bool available() const noexcept { return unavailable_.empty(); }
        [[nodiscard]] bool busy() const noexcept { return stage_ != Stage::Idle; }
        // что сейчас делается, чем закончилось или почему не вышло
        [[nodiscard]] const std::string &status() const noexcept { return available() ? status_ : unavailable_; }

        // Улучшить текстуры сцены и включить их показ. У каких улучшенная уже есть — те не трогаются.
        void start(ModelScene &scene)
        {
            cancel();
            status_.clear();
            skipped_.clear();
            jobs_.clear();
            for (std::size_t i = 0; i < scene.textures.size(); ++i)
                if (scene.textures[i].color && !scene.textures[i].enhanced && scene.textures[i].package)
                    jobs_.push_back({i, fileName(scene.textures[i]), false});
            if (jobs_.empty())
            {
                scene.enhanced = true;
                return;
            }
            try
            {
                for (const auto &folder : {input(), output()})
                {
                    std::filesystem::remove_all(folder); // остатки прошлого запуска
                    std::filesystem::create_directories(folder);
                }
                for (auto &job : jobs_)
                    job.upscale = !std::filesystem::exists(cache_ / job.file);
                owner_ = scene.entry;
                cursor_ = 0;
                stage_ = Stage::Sources;
            }
            catch (const std::exception &ex)
            {
                fail(ex.what());
            }
        }

        // прервать работу; уже посчитанное остаётся в кэше
        void cancel()
        {
            if (!busy())
                return;
            upscaler_.cancel();
            media_.releasePackages();
            stage_ = Stage::Idle;
            status_ = "Улучшение текстур прервано";
        }

        // один шаг работы; вызывается каждый кадр
        void update(ModelScene &scene)
        {
            if (!busy())
                return;
            if (scene.entry != owner_) // модель сменили
            {
                cancel();
                return;
            }
            try
            {
                step(scene);
            }
            catch (const std::exception &ex)
            {
                fail(ex.what());
            }
        }

    private:
        static constexpr const char *kProgram = "realesrgan-ncnn-vulkan";
        static constexpr const char *kModel = "realesrgan-x4plus";
        static constexpr int kScale = 4;               // эта модель умеет только ×4
        static constexpr std::uint32_t kMaxSide = 4096; // больше — 64+ МБ видеопамяти на текстуру

        enum class Stage
        {
            Idle,
            Sources, // пишем исходники в PNG
            Running, // работает программа
            Results, // забираем результат и грузим на видеокарту
        };

        struct Job
        {
            std::size_t texture = 0; // номер в ModelScene::textures
            std::string file;        // "death__death_body_diff.png" — имя в кэше и в рабочих папках
            bool upscale = false;    // в кэше нет — надо считать
        };

        [[nodiscard]] std::filesystem::path input() const { return cache_ / "_in"; }
        [[nodiscard]] std::filesystem::path output() const { return cache_ / "_out"; }

        // текстуры с одним именем бывают в разных пакетах, поэтому в имени файла — пакет и текстура
        [[nodiscard]] static std::string fileName(const SceneTexture &texture)
        {
            return texture.package->name + "__" + texture.name + ".png";
        }

        void step(ModelScene &scene)
        {
            const auto toUpscale = static_cast<std::size_t>(std::ranges::count(jobs_, true, &Job::upscale));
            switch (stage_)
            {
            case Stage::Idle:
                return;

            case Stage::Sources:
                while (cursor_ < jobs_.size() && !jobs_[cursor_].upscale)
                    ++cursor_;
                if (cursor_ < jobs_.size())
                {
                    writeSource(scene, jobs_[cursor_++]);
                    status_ = std::format("Готовлю исходники: {} из {}", cursor_, jobs_.size());
                    return;
                }
                media_.releasePackages();
                cursor_ = 0;
                stage_ = Stage::Results;
                if (toUpscale != 0)
                {
                    upscaler_.start({input(), output(), kModel, kScale});
                    stage_ = Stage::Running;
                }
                return;

            case Stage::Running:
                if (upscaler_.running())
                {
                    status_ = std::format("Real-ESRGAN считает: готово {} из {}", upscaler_.filesDone(), toUpscale);
                    return;
                }
                if (upscaler_.exitCode() != 0)
                    throw std::runtime_error(std::format("Real-ESRGAN завершился с кодом {}: {}",
                                                         upscaler_.exitCode().value_or(-1), upscaler_.outputTail()));
                stage_ = Stage::Results;
                return;

            case Stage::Results:
                if (cursor_ < jobs_.size())
                {
                    load(scene, jobs_[cursor_++]);
                    status_ = std::format("Загружаю улучшенные: {} из {}", cursor_, jobs_.size());
                    return;
                }
                std::filesystem::remove_all(input());
                std::filesystem::remove_all(output());
                scene.enhanced = true;
                stage_ = Stage::Idle;
                status_ = std::format("Улучшено текстур: {} из {}", jobs_.size() - skipped_.size(), jobs_.size());
                for (const auto &line : skipped_)
                    status_ += "\n" + line;
                return;
            }
        }

        // DDS из пакета → PNG в папку исходников
        void writeSource(const ModelScene &scene, Job &job)
        {
            const auto &texture = scene.textures[job.texture];
            try
            {
                const auto found = media_.find(*texture.package, texture.name, upak::ResourceKind::Dds);
                if (!found)
                    throw std::runtime_error("не найдена в пакете");
                write(input() / job.file, texture::encodePng(texture::decodeDds(found->data()), 1));
            }
            catch (const std::exception &ex)
            {
                skip(job, texture.name + ": " + ex.what());
            }
        }

        // результат программы (или готовый файл из кэша) → на видеокарту
        void load(ModelScene &scene, Job &job)
        {
            if (job.file.empty())
                return; // пропущена на шаге исходников
            auto &texture = scene.textures[job.texture];
            try
            {
                const auto cached = cache_ / job.file;
                if (!job.upscale)
                {
                    texture.enhanced.emplace(texture::decodePng(MappedFile{cached}.bytes()));
                    return;
                }
                const auto produced = output() / job.file;
                if (!std::filesystem::exists(produced))
                    throw std::runtime_error("программа не выдала картинку");
                const auto image = texture::fit(texture::decodePng(MappedFile{produced}.bytes()), kMaxSide);
                // сначала под временным именем: оборванная запись не должна остаться в кэше как готовая
                const auto partial = cache_ / (job.file + ".part");
                write(partial, texture::encodePng(image));
                std::filesystem::rename(partial, cached);
                texture.enhanced.emplace(image);
            }
            catch (const std::exception &ex)
            {
                skip(job, texture.name + ": " + ex.what());
            }
        }

        void skip(Job &job, std::string reason)
        {
            job.file.clear();
            job.upscale = false;
            skipped_.push_back(std::move(reason));
        }

        void fail(const std::string &reason)
        {
            upscaler_.cancel();
            media_.releasePackages();
            stage_ = Stage::Idle;
            status_ = "Улучшить текстуры не вышло: " + reason;
        }

        static void write(const std::filesystem::path &path, std::span<const unsigned char> bytes)
        {
            std::ofstream out{path, std::ios::binary};
            out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!out)
                throw std::runtime_error("не удалось записать " + path.string());
        }

        upak::Media &media_;
        std::filesystem::path cache_;
        upscale::Upscaler upscaler_;
        std::string unavailable_; // почему апскейлера нет; пусто — он на месте
        Stage stage_ = Stage::Idle;
        std::vector<Job> jobs_;
        std::size_t cursor_ = 0;                // следующая работа на текущем шаге
        const catalog::Entry *owner_ = nullptr; // для какой модели идёт работа
        std::string status_;
        std::vector<std::string> skipped_; // текстуры, которые улучшить не удалось, с причиной
    };
} // namespace viewer
