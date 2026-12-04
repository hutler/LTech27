#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>

namespace pickup {

using EntityId = std::uint64_t;
using PlayerId = std::uint32_t;
using Revision = std::uint64_t;

struct Position { float x, y, z = 0; };
constexpr float pickupReach = 2.0f;
enum class ItemKind { Battery, Keycard, Count };
enum class PickupStatus { Collected, Unavailable, Locked, OutOfReach, InventoryFull, NotInSight };

struct InventoryView {
    Revision revision = 0;
    std::array<unsigned, static_cast<std::size_t>(ItemKind::Count)> stacks{};
    unsigned count(ItemKind kind) const { return stacks.at(static_cast<std::size_t>(kind)); }
};

struct ItemView {
    ItemKind kind;
    Position position;
};

struct WorldView {
    Revision revision = 0;
    std::map<EntityId, ItemView> items;
};

// Carries its own presentation data even after the entity has been removed.
struct PickupEvent {
    Revision revision;
    EntityId source;
    ItemView item;
};

} // namespace pickup
