#pragma once

#include <array>
#include <cstddef>

namespace looper
{
namespace field_mapping
{
// Field keyboard columns run left to right. Lower A1..A8 use SDK indices 0..7;
// upper B1..B8 use indices 8..15. This mapping needs no board-driver types.
constexpr std::array<std::size_t, 8> kOverwriteKeys{{8, 9, 10, 11, 12, 13, 14, 15}};
constexpr std::array<std::size_t, 8> kOverdubKeys{{0, 1, 2, 3, 4, 5, 6, 7}};
}
}
