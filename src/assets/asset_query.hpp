#pragma once

#include <algorithm>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "asset.hpp"
#include "asset_kind.hpp"
#include "bod_document.hpp"
#include "catalog.hpp"
#include "media.hpp"
#include "model_assets.hpp"

namespace assets
{
    // Запросы к ресурсам модели — как SELECT с JOIN'ами по индексам:
    //
    //   assets::AssetQuery query{cat, media};
    //   auto textures = query.select("Death", assets::Select::Textures);
    //   auto both     = query.select("Death", assets::Select::Meshes | assets::Select::Animations);
    //
    // Связи (каждая — поиск по хешу имени, без перебора архива):
    //   модель ─Visual, AttachVisuals────────→ часть "пакет/имя"
    //   часть  ─то же имя, BOD Object3D──────→ описание части
    //   часть  ─то же имя, RAW───────────────→ меш
    //   меш    ─имена материалов внутри меша─→ BOD Material
    //   материал ─TextureParameter.Value─────→ DDS
    //   модель ─AnimationArray.AnimationLists→ AnimationList (scripts.obsp) ─AnimationName→ ANM
    //
    // Ресурс ищется в своём пакете, а если его там нет — в зависимостях пакета (manifest.bin).
    // Читается только то, что нужно для выбранного: для Animations меши не трогаются,
    // для Textures меши и материалы читаются, но в результат не попадают.
    //
    // Пока формат меша не разобран, имена материалов берутся из строк вида FF, u16 длина, текст
    // внутри меша. Принимается только имя, для которого в пакете есть BOD класса Material,
    // поэтому кости и прочие строки меша не проходят.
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
            Run run{{&model, {}, {}}, what, {}};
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
        struct Run
        {
            ModelAssets out;
            Select what;
            std::unordered_set<const upak::ResourceEntry *> seen; // один ресурс — одна строка результата
        };

        using Predicate = std::function<bool(std::span<const unsigned char>)>;

        void add(Run &run, AssetKind kind, std::string name, std::string via, const upak::FoundResource &res)
        {
            if (has(run.what, selectFor(kind)) && run.seen.insert(res.entry).second)
                run.out.assets.push_back({kind, std::move(name), std::move(via), res});
        }

        // Ресурс по имени и типу: в pkg, затем в его зависимостях из manifest.bin.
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
            return std::nullopt;
        }

        // "armor/base_bodya" → пакет armor и имя base_bodya; "death" → пакет модели
        std::pair<const manifest::PackageEntry *, std::string_view> splitPart(const Run &run, std::string_view part) const
        {
            const auto slash = part.find('/');
            if (slash == std::string_view::npos)
                return {run.out.model->package, part};
            return {cat_.manifest().findPackage(part.substr(0, slash)), part.substr(slash + 1)};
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

            if (has(run.what, Select::Descriptions))
            {
                if (const auto d = findNear(*pkg, name, upak::ResourceKind::Bod, classIs("Object3D")))
                    add(run, AssetKind::Description, std::string(name), part, *d);
                else
                    run.out.missing.push_back("описание части " + part);
            }

            if (!has(run.what, Select::Meshes | Select::Materials | Select::Textures))
                return;
            const auto mesh = findNear(*pkg, name, upak::ResourceKind::Raw);
            if (!mesh)
            {
                run.out.missing.push_back("меш части " + part);
                return;
            }
            add(run, AssetKind::Mesh, std::string(name), part, *mesh);

            if (has(run.what, Select::Materials | Select::Textures))
                for (const auto &material : stringsInMesh(mesh->data()))
                    if (const auto m = findNear(*mesh->package, material, upak::ResourceKind::Bod, classIs("Material")))
                    {
                        add(run, AssetKind::Material, material, part, *m);
                        if (has(run.what, Select::Textures))
                            joinTextures(run, material, *m);
                    }
        }

        void joinTextures(Run &run, const std::string &material, const upak::FoundResource &res)
        {
            FileReader r{res.data()};
            const auto doc = obsp::bod::Document::parse(r);
            const auto *root = doc.rootObject();
            const auto *params = root ? root->find("Parameters") : nullptr;
            if (!params)
                return;
            for (const auto &item : params->items)
            {
                const auto *p = doc.resolve(item);
                if (!p || p->className.name != "TextureParameter")
                    continue;
                const auto *value = p->find("Value");
                if (!value || !value->isText() || value->text.empty())
                    continue;
                if (const auto t = findNear(*res.package, value->text, upak::ResourceKind::Dds))
                    add(run, AssetKind::Texture, value->text, material, *t);
                else
                    run.out.missing.push_back("текстура " + value->text + " (материал " + material + ")");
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

        // Строки FF, u16 длина, текст внутри меша, без повторов, в порядке появления.
        static std::vector<std::string> stringsInMesh(std::span<const unsigned char> mesh)
        {
            std::vector<std::string> out;
            std::unordered_set<std::string> seen;
            for (std::size_t i = 0; i + 3 < mesh.size(); ++i)
            {
                if (mesh[i] != 0xFF)
                    continue;
                const std::size_t length = mesh[i + 1] | (std::size_t{mesh[i + 2]} << 8);
                if (length < 2 || length > 128 || i + 3 + length > mesh.size())
                    continue;
                const auto text = mesh.subspan(i + 3, length);
                if (!std::ranges::all_of(text, [](unsigned char c) { return c > 0x20 && c < 0x7F; }))
                    continue;
                std::string s(text.begin(), text.end());
                if (seen.insert(s).second)
                    out.push_back(std::move(s));
                i += 2 + length;
            }
            return out;
        }

        const catalog::Catalog &cat_;
        upak::Media &media_;
    };
} // namespace assets
