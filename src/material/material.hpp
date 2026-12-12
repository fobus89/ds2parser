#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bod_document.hpp"

namespace material
{
    // Материал — ресурс BOD класса Material: шейдер и его параметры.
    //
    // Пример — armor/Base_BodyA01:
    //   Name       = "Base_BodyA01"
    //   ShaderName = "d2_character_emis"
    //   Parameters = карта "имя параметра" → объект:
    //     DiffuseMap1    TextureParameter  Value = "Base_Body_Diff"   цвет; альфа — вырез (волосы, рваная ткань)
    //                                      PackageID = 10504          номер пакета (manifest.bin), где искать текстуру
    //     NormalMap1     TextureParameter  Value = "Base_Body_Norm"
    //     SpecularMap1   TextureParameter  Value = "Base_Body_Spec"
    //     EmissiveMap1   TextureParameter  Value = "Base_Body_Emis"   свечение
    //     EmissiveColor1 Vector4Parameter  Value = [2.44, 2.44, 2.44, 1]
    //     SpecularColor1 Vector4Parameter  Value = [1, 1, 1, 1]
    // Value у TextureParameter — имя ресурса-текстуры (DDS) в том же пакете.
    struct Material
    {
        std::string name;
        std::string shader;
        std::vector<std::pair<std::string, std::string>> textures;         // параметр → имя текстуры
        std::vector<std::uint16_t> texturePackages; // по числу на строку textures: PackageID — пакет, с которого
                                                    // начинать поиск текстуры (0 — не указан)
        std::vector<std::pair<std::string, std::array<float, 4>>> vectors; // параметр → 4 числа
        std::vector<std::pair<std::string, float>> floats;                 // параметр → число

        explicit Material(const obsp::bod::Document &doc)
        {
            const auto *root = doc.rootObject();
            if (!root || root->className.name != "Material")
                throw std::runtime_error("Material: корневой объект — не Material");
            if (const auto *v = root->find("Name"); v && v->isText())
                name = v->text;
            if (const auto *v = root->find("ShaderName"); v && v->isText())
                shader = v->text;

            const auto *parameters = root->find("Parameters");
            if (!parameters)
                return;
            for (const auto &item : parameters->items)
            {
                const auto *p = doc.resolve(item);
                if (!p || item.tag != obsp::bod::Tag::Object)
                    continue; // ключи карты — строки, пропускаем
                const auto *paramName = p->find("Name");
                const auto *value = p->find("Value");
                if (!paramName || !paramName->isText() || !value)
                    continue;

                if (p->className.name == "TextureParameter" && value->isText())
                {
                    textures.emplace_back(paramName->text, value->text);
                    const auto *package = p->find("PackageID");
                    texturePackages.push_back(package ? static_cast<std::uint16_t>(package->integer) : 0);
                }
                else if (p->className.name == "Vector4Parameter" && value->items.size() == 4)
                {
                    std::array<float, 4> v{};
                    for (std::size_t i = 0; i < 4; ++i)
                        v[i] = value->items[i].number;
                    vectors.emplace_back(paramName->text, v);
                }
                else if (p->className.name == "FloatParameter" && value->tag == obsp::bod::Tag::F32)
                    floats.emplace_back(paramName->text, value->number);
            }
        }

        // имя текстуры параметра; nullptr — такого параметра нет или текстура не задана
        [[nodiscard]] const std::string *texture(std::string_view parameter) const noexcept
        {
            for (const auto &[key, value] : textures)
                if (key == parameter && !value.empty())
                    return &value;
            return nullptr;
        }

        [[nodiscard]] const std::array<float, 4> *vector(std::string_view parameter) const noexcept
        {
            for (const auto &[key, value] : vectors)
                if (key == parameter)
                    return &value;
            return nullptr;
        }

        [[nodiscard]] const float *number(std::string_view parameter) const noexcept
        {
            for (const auto &[key, value] : floats)
                if (key == parameter)
                    return &value;
            return nullptr;
        }
    };
} // namespace material
