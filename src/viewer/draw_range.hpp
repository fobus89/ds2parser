#pragma once

#include <cstddef>
#include <optional>

namespace viewer
{
    // Кусок части с одним материалом: indexCount индексов, начиная с indexStart.
    struct DrawRange
    {
        std::size_t indexStart = 0;
        std::size_t indexCount = 0;
        std::optional<std::size_t> material; // номер в ModelScene::materials
    };
} // namespace viewer
