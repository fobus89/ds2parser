#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "asset.hpp"
#include "asset_kind.hpp"
#include "bod_document.hpp"
#include "catalog.hpp"
#include "material.hpp"
#include "media.hpp"
#include "mesh.hpp"
#include "model_assets.hpp"
#include "part_visual.hpp"

namespace assets
{
    // Запросы к ресурсам модели — как SELECT с JOIN'ами по индексам:
    //
    //   assets::AssetQuery query{cat, media};
    //   auto textures = query.select("Death", assets::Select::Textures);
    //   auto both     = query.select("Death", assets::Select::Meshes | assets::Select::Animations);
    //
    // Связи (каждая — поиск по хешу имени, без перебора архива):
    //   модель   ─Visual, AttachVisuals────────→ часть "пакет/имя"
    //   часть    ─то же имя, BOD Object3D──────→ описание части
    //   описание ─Visuals: MeshName────────────→ меш (нет описания — меш с именем части)
    //   меш      ─Part::materials (MeshID)─────→ BOD Material
    //   материал ─TextureParameter.Value───────→ DDS
    //   модель   ─AnimationArray.AnimationLists→ AnimationList (scripts.obsp) ─AnimationName→ ANM
    //
    // Ресурс ищется в своём пакете, потом в зависимостях пакета (manifest.bin), потом по индексу
    // всего архива — и берётся оттуда, только если имя встречается ровно в одном пакете.
    // Читается только то, что нужно для выбранного: для Animations меши не трогаются,
    // для Textures описания, меши и материалы читаются, но в результат не попадают.
    // У меша читается только начало (описания частей) — вершины остаются нетронутыми.
    class AssetQuery
    {
    public:
        AssetQuery(const catalog::Catalog &cat, upak::Media &media) : cat_{cat}, media_{media} {}

        // модель по имени из каталога (точное совпадение — первым)
        [[nodiscard]] ModelAssets select(std::string_view modelName, Select what)
        {
            const auto found = cat_.search(modelName);
            if (found.empty())
                throw std::runtime_error("assets: модель " + std::string(modelName) + " не найдена");
            return select(*found.front(), what);
        }

        [[nodiscard]] ModelAssets select(const catalog::Entry &model, Select what)
        {
            Run run;
            run.out.model = &model;
            run.what = what;
            if (!model.package)
                throw std::runtime_error("assets: у модели " + model.name + " нет пакета в manifest.bin");

            if (has(what, Select::Descriptions | Select::Meshes | Select::Materials | Select::Textures))
            {
                std::vector<std::string> parts{model.visual};
                parts.insert(parts.end(), model.attachments.begin(), model.attachments.end());
                for (const auto &part : parts)
                    if (!part.empty())
                        joinPart(run, part);
            }
            if (has(what, Select::Animations))
                joinAnimations(run);
            return std::move(run.out);
        }

    private:
        static constexpr std::size_t kNotSelected = static_cast<std::size_t>(-1);

        struct Run
        {
            ModelAssets out;
            Select what = Select::None;
            std::unordered_map<const upak::ResourceEntry *, std::size_t> seen; // ресурс → номер в результате
        };

        using Predicate = std::function<bool(std::span<const unsigned char>)>;

        // Добавляет ресурс в результат (один раз) и связь от parent к нему.
        // Возвращает номер ресурса или kNotSelected, если этот вид не выбран.
        std::size_t add(Run &run, AssetKind kind, std::string name, std::string via, const upak::FoundResource &res,
                        std::size_t parent = kNotSelected)
        {
            if (!has(run.what, selectFor(kind)))
                return kNotSelected;
            auto [it, isNew] = run.seen.try_emplace(res.entry, run.out.assets.size());
            if (isNew)
                run.out.assets.push_back({kind, std::move(name), std::move(via), res});
            if (parent != kNotSelected)
                run.out.links.push_back({parent, it->second});
            return it->second;
        }

        // Ресурс по имени и типу: в pkg, затем в его зависимостях из manifest.bin,
        // затем по индексу всего архива (если имя есть ровно в одном пакете).
        // accept — дополнительная проверка данных (например, класс BOD).
        std::optional<upak::FoundResource> findNear(const manifest::PackageEntry &pkg, std::string_view name,
                                                    upak::ResourceKind kind, const Predicate &accept = {})
        {
            const auto look = [&](const manifest::PackageEntry &p) -> std::optional<upak::FoundResource>
            {
                if (!media_.holds(p))
                    return std::nullopt;
                const auto &opened = media_.package(p);
                for (const auto *entry : opened.find(name))
                {
                    const auto data = opened.data(*entry);
                    if (upak::detectKind(data) == kind && (!accept || accept(data)))
                        return upak::FoundResource{&p, &opened, entry, kind};
                }
                return std::nullopt;
            };
            if (auto r = look(pkg))
                return r;
            for (const auto *dep : media_.dependencies(pkg))
                if (auto r = look(*dep))
                    return r;

            // По индексу всего архива — только если имя встречается ровно в одном пакете.
            // Если пакетов несколько, не гадаем (и не распаковываем их все ради проверки).
            if (const auto owners = media_.packagesWith(name); owners.size() == 1)
                return look(*owners.front());
            return std::nullopt;
        }

        // "armor/base_bodya" → пакет armor и имя base_bodya; "death" → пакет модели.
        // Имя пакета в описаниях бывает с большой буквы ("Absolom/absolom_body"), в manifest.bin — всегда с маленькой.
        std::pair<const manifest::PackageEntry *, std::string_view> splitPart(const Run &run, std::string_view part) const
        {
            const auto slash = part.find('/');
            if (slash == std::string_view::npos)
                return {run.out.model->package, part};
            std::string package(part.substr(0, slash));
            for (auto &c : package)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return {cat_.manifest().findPackage(package), part.substr(slash + 1)};
        }

        static std::string rootClass(std::span<const unsigned char> bod)
        {
            FileReader r{bod};
            const auto doc = obsp::bod::Document::parse(r);
            const auto *root = doc.rootObject();
            return root ? root->className.name : std::string{};
        }

        static Predicate classIs(std::string_view name)
        {
            return [name](std::span<const unsigned char> data) { return rootClass(data) == name; };
        }

        void joinPart(Run &run, const std::string &part)
        {
            const auto [pkg, name] = splitPart(run, part);
            if (!pkg)
            {
                run.out.missing.push_back("пакет части " + part);
                return;
            }

            // описание части говорит, какие меши и какие их части нужны
            std::vector<PartVisual> visuals;
            auto descriptionIndex = kNotSelected;
            const auto description = findNear(*pkg, name, upak::ResourceKind::Bod, classIs("Object3D"));
            if (description)
            {
                descriptionIndex = add(run, AssetKind::Description, std::string(name), part, *description);
                FileReader r{description->data()};
                visuals = readPartVisuals(obsp::bod::Document::parse(r));
            }
            else if (has(run.what, Select::Descriptions))
                run.out.missing.push_back("описание части " + part);

            if (!has(run.what, Select::Meshes | Select::Materials | Select::Textures))
                return;

            // Описание есть, а строк Visuals в нём нет — у части нет меша: это помощник из одних
            // узлов и физики (target_helper). Меш с именем части ищем, только когда описания нет вовсе.
            std::vector<std::string> meshNames;
            for (const auto &visual : visuals)
                if (std::ranges::find(meshNames, visual.meshName) == meshNames.end())
                    meshNames.push_back(visual.meshName);
            if (!description)
                meshNames.emplace_back(name);

            for (const auto &meshName : meshNames)
            {
                const auto found = findNear(description ? *description->package : *pkg, meshName,
                                            upak::ResourceKind::Raw, mesh::Mesh::looksLike);
                if (!found)
                {
                    run.out.missing.push_back("меш " + meshName + " (часть " + part + ")");
                    continue;
                }
                const auto meshIndex = add(run, AssetKind::Mesh, meshName, part, *found, descriptionIndex);
                if (has(run.what, Select::Materials | Select::Textures))
                    joinMaterials(run, meshName, *found, meshIndex, visuals);
            }
        }

        // материалы тех частей меша, которые названы в описании (нет описания — всех частей)
        void joinMaterials(Run &run, const std::string &meshName, const upak::FoundResource &found,
                           std::size_t meshIndex, const std::vector<PartVisual> &visuals)
        {
            const mesh::Mesh parsed{found.data()};
            std::vector<std::string> names;
            for (std::size_t i = 0; i < parsed.parts.size(); ++i)
            {
                const bool used = visuals.empty() || std::ranges::any_of(visuals, [&](const PartVisual &v) {
                                      return v.meshId == i && v.meshName == meshName;
                                  });
                if (!used)
                    continue;
                for (const auto &range : parsed.parts[i].materials)
                    if (std::ranges::find(names, range.name) == names.end())
                        names.push_back(range.name);
            }

            for (const auto &name : names)
            {
                const auto m = findNear(*found.package, name, upak::ResourceKind::Bod, classIs("Material"));
                if (!m)
                {
                    run.out.missing.push_back("материал " + name + " (меш " + meshName + ")");
                    continue;
                }
                const auto materialIndex = add(run, AssetKind::Material, name, meshName, *m, meshIndex);
                if (has(run.what, Select::Textures))
                    joinTextures(run, name, *m, materialIndex);
            }
        }

        void joinTextures(Run &run, const std::string &materialName, const upak::FoundResource &res,
                          std::size_t materialIndex)
        {
            FileReader r{res.data()};
            const material::Material parsed{obsp::bod::Document::parse(r)};
            for (const auto &[parameter, texture] : parsed.textures)
            {
                if (texture.empty())
                    continue;
                if (const auto t = findNear(*res.package, texture, upak::ResourceKind::Dds))
                    add(run, AssetKind::Texture, texture, materialName, *t, materialIndex);
                else
                    run.out.missing.push_back("текстура " + texture + " (материал " + materialName + ")");
            }
        }

        void joinAnimations(Run &run)
        {
            const auto doc = cat_.description(*run.out.model);
            const auto *root = doc ? doc->rootObject() : nullptr;
            const auto *array = root ? root->find("AnimationArray") : nullptr;
            const auto *arrayObject = array ? doc->resolve(*array) : nullptr;
            const auto *lists = arrayObject ? arrayObject->find("AnimationLists") : nullptr;
            if (!lists)
                return;

            const auto &scripts = cat_.scripts();
            for (const auto &item : lists->items)
            {
                if (!item.ref)
                    continue;
                const auto *rec = scripts.findRecord(*item.ref);
                const auto *pkg = rec ? cat_.manifest().findPackage(rec->packageId) : nullptr;
                if (!rec || !pkg)
                {
                    run.out.missing.push_back("список анимаций по ссылке");
                    continue;
                }
                const auto listDoc = scripts.bod(*rec);
                const auto *listRoot = listDoc.rootObject();
                const auto *anims = listRoot ? listRoot->find("Animations") : nullptr;
                if (!anims)
                    continue;
                for (const auto &a : anims->items)
                {
                    const auto *desc = listDoc.resolve(a);
                    if (!desc)
                        continue;
                    const auto name = clipName(*desc);
                    if (name.empty())
                        continue;
                    if (const auto anm = findNear(*pkg, name, upak::ResourceKind::Anm))
                        add(run, AssetKind::Animation, name, rec->fullName, *anm);
                    else
                        run.out.missing.push_back("анимация " + name + " (" + rec->fullName + ")");
                }
            }
        }

        // Имя клипа (ANM) у AnimationDesc: AnimationName ("D_GHook_ZipSettle"), а если его нет —
        // Name без пометок в скобках ("Alert_Glance_L_End", "_GHook_LnchF (NoPreload)" → "_GHook_LnchF").
        // Name — логическое имя анимации, AnimationName — файл; у Death они разные в 968 из 1025.
        static std::string clipName(const obsp::bod::Object &desc)
        {
            if (const auto *v = desc.find("AnimationName"); v && v->isText() && !v->text.empty())
                return v->text;
            const auto *v = desc.find("Name");
            if (!v || !v->isText())
                return {};
            std::string_view text = v->text;
            if (const auto mark = text.find(" ("); mark != std::string_view::npos)
                text = text.substr(0, mark);
            return std::string(text);
        }

        const catalog::Catalog &cat_;
        upak::Media &media_;
    };
} // namespace assets
