#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace rumination
{
// A new seed for each copy of a plugin, so two in a project don't move or roll together. The capsule takes one as it is
// made, and its tests give it a fixed one instead. From Sloth No More.
inline std::uint32_t freshSeed() noexcept
{
    static std::atomic<std::uint32_t> copies { 0 };
    const auto now = static_cast<std::uint64_t> (std::chrono::steady_clock::now().time_since_epoch().count());
    const auto mixed = (now + 0x9e3779b97f4a7c15u * (copies.fetch_add (1) + 1u)) * 0xbf58476d1ce4e5b9u;
    return static_cast<std::uint32_t> (mixed >> 32);
}
}
