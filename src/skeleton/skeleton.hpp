#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "bod_document.hpp"
#include "math3d.hpp"
#include "node.hpp"

namespace skeleton
{
    // Скелет модели в позе покоя: дерево узлов из описания (Object3D.Skeleton → Skeleton3D → Node3D...).
    //
    // Нужен, чтобы поставить на место статичные части: их вершины записаны в координатах
    // узла RefNode, и в пространство модели их переводит Node::world этого узла.
    // Узлы идут в порядке обхода дерева: родитель всегда раньше своих детей.
    struct Skeleton
    {
        std::vector<Node> nodes;

        Skeleton() = default;

        explicit Skeleton(const obsp::bod::Document &description)
        {
            const auto *root = description.rootObject();
            const auto *value = root ? root->find("Skeleton") : nullptr;
            if (const auto *object = value ? description.resolve(*value) : nullptr)
                add(description, *object, std::nullopt, 0);
        }

        // узел по имени; nullptr — такого нет. Если имён несколько, берётся первый в порядке обхода.
        [[nodiscard]] const Node *find(std::string_view name) const noexcept
        {
            for (const auto &node : nodes)
                if (node.name == name)
                    return &node;
            return nullptr;
        }

    private:
        static constexpr std::size_t kMaxDepth = 256;

        static math3d::Vec3 vector(const obsp::bod::Object &object, std::string_view property, math3d::Vec3 fallback)
        {
            const auto *value = object.find(property);
            if (!value || value->items.size() != 3)
                return fallback;
            const auto number = [](const obsp::bod::Value &item) {
                return item.tag == obsp::bod::Tag::F32 ? item.number : static_cast<float>(item.integer);
            };
            return {number(value->items[0]), number(value->items[1]), number(value->items[2])};
        }

        void add(const obsp::bod::Document &doc, const obsp::bod::Object &object, std::optional<std::size_t> parent,
                 std::size_t depth)
        {
            if (depth > kMaxDepth)
                throw std::runtime_error("Скелет: слишком глубокое дерево узлов");

            Node node;
            if (const auto *name = object.find("Name"); name && name->isText())
                node.name = name->text;
            node.position = vector(object, "Position", {});
            node.rotation = vector(object, "Rotation", {});
            node.scale = vector(object, "Scale", {1, 1, 1});
            node.parent = parent;
            node.world = math3d::compose(node.position, node.rotation, node.scale);
            if (parent)
                node.world = math3d::multiply(nodes[*parent].world, node.world);

            const auto index = nodes.size();
            nodes.push_back(std::move(node));
            if (const auto *children = object.find("Children"))
                for (const auto &child : children->items)
                    if (const auto *childObject = doc.resolve(child))
                        add(doc, *childObject, index, depth + 1);
        }
    };
} // namespace skeleton
