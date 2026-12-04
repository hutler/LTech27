#pragma once

#include "types.hpp"

namespace pickup {

using ConnectionId = std::uint32_t;
using RequestId = std::uint64_t;

struct PickupRequest {
    RequestId number;
    EntityId target;
};

struct PickupReply {
    RequestId number;
    PickupStatus status;
    InventoryView inventory; // Private snapshot for the requesting player.
};

struct JoinSnapshot {
    WorldView world;
    InventoryView ownInventory;
};

} // namespace pickup
