#pragma once

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "manifest.hpp"
#include "scripts_obsp.hpp"
#include "catalog_entry.hpp"

namespace catalog
{
    // Каталог моделей: объединяет scripts.obsp и manifest.bin.
    //
    //   const catalog::Catalog cat{"scripts.obsp", "manifest.bin"};
    //   for (const auto *e : cat.search("death"))
    //       std::println("{}: {} + {} частей", e->name, e->visual, e->attachments.size());
    //
    // Описание класса ищется так: своё (ссылкой или внутри класса), иначе — у родителя,
    // и так вверх по цепочке. В каталог попадают описания, у которых есть Visual или
    // AttachVisuals, плюс такие описания, на которые не ссылается ни один класс.
    class Catalog
    {
    public:
        Catalog(const std::filesystem::path &scriptsPath, const std::filesystem::path &manifestPath)
            : scripts_{scriptsPath}, manifest_{manifestPath}
        {
            build();
        }

        [[nodiscard]] const obsp::ScriptsObsp &scripts() const noexcept { return scripts_; }
        [[nodiscard]] const manifest::Manifest &manifest() const noexcept { return manifest_; }
        [[nodiscard]] const std::vector<Entry> &entries() const noexcept { return entries_; }

        // Описание модели целиком (BOD-документ): Visual, AttachVisuals, AnimationArray и всё остальное.
        // Читается заново при каждом вызове — в памяти каталога хранятся только строки.
        [[nodiscard]] std::optional<obsp::bod::Document> description(const Entry &e) const
        {
            if (!e.classRecord)
                return scripts_.bod(*e.descriptionRecord);
            auto desc = resolve(*e.classRecord);
            if (!desc)
                return std::nullopt;
            return std::move(desc->document);
        }

        // записи, которые не удалось разобрать, с причиной
        [[nodiscard]] const std::vector<std::string> &diagnostics() const noexcept { return diagnostics_; }

        // поиск по части имени без учёта регистра; точные совпадения первыми
        [[nodiscard]] std::vector<const Entry *> search(std::string_view text) const
        {
            const auto needle = lower(text);
            std::vector<const Entry *> exact, partial;
            for (const auto &e : entries_)
            {
                const auto name = lower(e.name);
                if (name == needle)
                    exact.push_back(&e);
                else if (name.find(needle) != std::string::npos)
                    partial.push_back(&e);
            }
            exact.insert(exact.end(), partial.begin(), partial.end());
            return exact;
        }

    private:
        struct Description
        {
            obsp::bod::Document document;
            const obsp::RecordEntry *record = nullptr; // nullptr — описание внутри класса
        };

        static std::string lower(std::string_view s)
        {
            std::string out(s);
            for (auto &c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        // Описание класса: своё или ближайшего родителя. nullopt — описания нет
        // (родитель — встроенный класс движка) или оно записано байткодом.
        std::optional<Description> resolve(const obsp::RecordEntry &cls) const
        {
            const obsp::RecordEntry *current = &cls;
            std::unordered_set<const obsp::RecordEntry *> seen;
            while (current && seen.insert(current).second)
            {
                auto decl = scripts_.classDeclaration(*current);
                using Kind = obsp::ClassDeclaration::DescriptionKind;
                switch (decl.descriptionKind)
                {
                case Kind::Reference:
                {
                    const auto *rec = scripts_.findRecord(*decl.descriptionRef);
                    if (!rec)
                        throw std::runtime_error("ссылка на описание ведёт на несуществующую запись");
                    return Description{scripts_.bod(*rec), rec};
                }
                case Kind::Inline:
                    return Description{std::move(*decl.inlineDescription), nullptr};
                case Kind::Unreadable:
                    return std::nullopt;
                case Kind::None:
                {
                    const auto it = classesByFullName_.find(decl.parentName);
                    current = it == classesByFullName_.end() ? nullptr : it->second;
                    break;
                }
                }
            }
            return std::nullopt;
        }

        // Visual и AttachVisuals корневого объекта описания; false — их нет
        static bool readVisuals(const obsp::bod::Document &doc, Entry &e)
        {
            const auto *root = doc.rootObject();
            if (!root)
                return false;
            e.descriptionClass = root->className.name;
            if (const auto *v = root->find("Visual"); v && v->isText())
                e.visual = v->text;
            if (const auto *a = root->find("AttachVisuals"))
                for (const auto &item : a->items)
                    if (item.isText())
                        e.attachments.push_back(item.text);
            return !e.visual.empty() || !e.attachments.empty();
        }

        void build()
        {
            const auto &records = scripts_.records();
            for (const auto &rec : records)
                if (rec.kind == obsp::RecordKind::ClassDeclaration)
                    classesByFullName_.emplace(rec.fullName, &rec);

            std::unordered_set<const obsp::RecordEntry *> usedDescriptions;

            // 1. Классы и их описания
            for (const auto &rec : records)
            {
                if (rec.kind != obsp::RecordKind::ClassDeclaration)
                    continue;
                try
                {
                    auto desc = resolve(rec);
                    if (!desc)
                        continue;
                    Entry e;
                    e.name = rec.shortName;
                    e.classRecord = &rec;
                    e.descriptionRecord = desc->record;
                    e.package = manifest_.findPackage(static_cast<std::uint16_t>(rec.packageId));
                    if (!readVisuals(desc->document, e))
                        continue;
                    if (desc->record)
                        usedDescriptions.insert(desc->record);
                    entries_.push_back(std::move(e));
                }
                catch (const std::exception &ex)
                {
                    diagnostics_.push_back(rec.fullName + ": " + ex.what());
                }
            }

            // 2. Описания с моделью, на которые не ссылается ни один класс
            for (const auto &rec : records)
            {
                if (rec.kind == obsp::RecordKind::ClassDeclaration || usedDescriptions.contains(&rec))
                    continue;
                try
                {
                    Entry e;
                    e.name = rec.shortName;
                    e.descriptionRecord = &rec;
                    e.package = manifest_.findPackage(static_cast<std::uint16_t>(rec.packageId));
                    if (readVisuals(scripts_.bod(rec), e))
                        entries_.push_back(std::move(e));
                }
                catch (const std::exception &ex)
                {
                    diagnostics_.push_back(rec.fullName + ": " + ex.what());
                }
            }

            std::ranges::sort(entries_, [](const Entry &a, const Entry &b)
                              {
            const auto x = lower(a.name), y = lower(b.name);
            return x != y ? x < y : a.record().fullName < b.record().fullName; });
        }

        obsp::ScriptsObsp scripts_;
        manifest::Manifest manifest_;
        std::unordered_map<std::string, const obsp::RecordEntry *> classesByFullName_;
        std::vector<Entry> entries_;
        std::vector<std::string> diagnostics_;
    };
} // namespace catalog
