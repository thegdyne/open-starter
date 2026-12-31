#pragma once

#include <algorithm>
#include <atomic>
#include <functional>
#include <utility>
#include <vector>

namespace engine
{
// Where each control's value is, by its entry in the capsule's parameter table. The sound asks for every control in every
// block, so a control is found by halving the list, not by walking along it: with 285 controls, walking took a quarter of
// all the time Hold Music's sound had.
class ControlValues
{
public:
    using Value = std::atomic<float>;
    using Entry = std::pair<const void*, const Value*>;

    // Before any sound: it allocates. In the host's order.
    void add (const void* key, const Value* value)
    {
        inOrder.emplace_back (key, value);
        const auto at = std::lower_bound (sorted.begin(), sorted.end(), key, before);
        sorted.insert (at, { key, value });
    }

    // On any thread. Null if there is no such control.
    const Value* find (const void* key) const noexcept
    {
        const auto at = std::lower_bound (sorted.begin(), sorted.end(), key, before);
        return at != sorted.end() && at->first == key ? at->second : nullptr;
    }

    // The controls in the order they were added.
    const std::vector<Entry>& all() const noexcept { return inOrder; }

private:
    static bool before (const Entry& entry, const void* key) noexcept { return std::less<const void*> {}(entry.first, key); }

    std::vector<Entry> inOrder, sorted;
};
}
