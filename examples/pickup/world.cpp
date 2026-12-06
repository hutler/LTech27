#include "world.hpp"

namespace pickup {

float PickupItem::distanceSquaredTo(Position playerPosition) const {
    const float dx = position.x - playerPosition.x;
    const float dy = position.y - playerPosition.y;
    const float dz = position.z - playerPosition.z;
    return dx * dx + dy * dy + dz * dz;
}

std::optional<PickupStatus> PickupItem::refusalAt(Position playerPosition) const {
    if (locked) return PickupStatus::Locked;
    if (distanceSquaredTo(playerPosition) > pickupReach * pickupReach) return PickupStatus::OutOfReach;
    return std::nullopt;
}

bool Inventory::tryAdd(ItemKind kind, unsigned amount) {
    auto& count = contents_.stacks.at(static_cast<std::size_t>(kind));
    if (!amount || count >= stackLimit || amount > stackLimit - count) return false;
    count += amount;
    ++contents_.revision;
    return true;
}

EntityId World::spawn(PickupItem item) {
    const EntityId id = nextEntity_++;
    items_.emplace(id, item);
    ++revision_;
    return id;
}

TakeResult World::take(PlayerId playerId, EntityId target, std::optional<EntityId> focused) {
    Player& player = players_.at(playerId);
    const auto found = items_.find(target);
    if (found == items_.end()) return {PickupStatus::Unavailable, std::nullopt};

    const PickupItem& item = found->second;
    const bool inSight = !focused || *focused == target;
    unsigned amount = 1;
    if (rule_) {
        const int space = int(Inventory::stackLimit) - int(player.inventory.view().count(item.kind));
        const auto decision = rule_->pickupUse(item.locked, item.distanceSquaredTo(player.position), pickupReach, inSight, space);
        if (decision.status != PickupStatus::Collected) return {decision.status, std::nullopt};
        amount = decision.amount;
    } else {
        if (auto refusal = item.refusalAt(player.position)) return {*refusal, std::nullopt};
        if (!inSight) return {PickupStatus::NotInSight, std::nullopt};
    }

    // Single writer: publish only after both inventory and world have changed.
    if (!player.inventory.tryAdd(item.kind, amount)) return {PickupStatus::InventoryFull, std::nullopt};
    const PickupEvent event{++revision_, target, {item.kind, item.position}};
    items_.erase(found);
    return {PickupStatus::Collected, event};
}

void World::restore(PlayerId player, InventoryView inventory, Revision revision, const std::vector<EntityId>& removed) {
    players_.at(player).inventory = Inventory(inventory);
    for (auto id : removed) items_.erase(id);
    revision_ = revision;
}

WorldView World::view() const {
    WorldView snapshot{revision_, {}};
    for (const auto& [id, item] : items_) {
        snapshot.items.emplace(id, ItemView{item.kind, item.position});
    }
    return snapshot;
}

} // namespace pickup
