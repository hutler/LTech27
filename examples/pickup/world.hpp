#pragma once

#include "types.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace pickup {

struct PickupItem {
    ItemKind kind;
    Position position;
    bool locked = false;

    float distanceSquaredTo(Position playerPosition) const;
    std::optional<PickupStatus> refusalAt(Position playerPosition) const;
};

class Inventory {
public:
    Inventory() = default;
    explicit Inventory(InventoryView saved) : contents_(saved) {}
    static constexpr unsigned stackLimit = 3;
    bool tryAdd(ItemKind kind, unsigned amount = 1);
    const InventoryView& view() const { return contents_; }

private:
    InventoryView contents_;
};

struct Player {
    Position position;
    Inventory inventory{};
};

struct TakeResult {
    PickupStatus status;
    std::optional<PickupEvent> event;
};

struct PickupDecision {
    PickupStatus status;
    unsigned amount;
};

class PickupRule {
public:
    virtual ~PickupRule() = default;
    virtual PickupDecision pickupUse(bool locked, float distanceSq, float reach, bool focused, int space) const = 0;
};

class World {
public:
    explicit World(std::map<PlayerId, Player> players, const PickupRule* rule = nullptr)
        : players_(std::move(players)), rule_(rule) {}
    EntityId spawn(PickupItem item);
    void addPlayer(PlayerId id, Position position) { players_.try_emplace(id, Player{position}); }
    void removePlayer(PlayerId id) { players_.erase(id); }
    TakeResult take(PlayerId player, EntityId target, std::optional<EntityId> focused = std::nullopt);
    void move(PlayerId player, Position position) { players_.at(player).position = position; }
    bool available(EntityId id) const { return items_.count(id) != 0; }
    WorldView view() const;
    void restore(PlayerId player, InventoryView inventory, Revision revision, const std::vector<EntityId>& removed);
    const InventoryView& inventory(PlayerId player) const { return players_.at(player).inventory.view(); }

private:
    std::map<PlayerId, Player> players_;
    const PickupRule* rule_;
    std::map<EntityId, PickupItem> items_;
    EntityId nextEntity_ = 1;
    Revision revision_ = 0;
};

} // namespace pickup
