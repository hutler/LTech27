#pragma once

#include "protocol.hpp"

#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace pickup {

class Client {
public:
    explicit Client(JoinSnapshot initial)
        : world_(std::move(initial.world)), inventory_(initial.ownInventory),
          joinedAt_(world_.revision) {}

    std::optional<PickupRequest> pressUse(EntityId focused) {
        if (world_.items.count(focused) == 0) return std::nullopt;
        const RequestId id = nextRequest_++;
        pending_.insert(id);
        feedback_.reset();
        return PickupRequest{id, focused};
    }

    void receive(const PickupReply& reply) {
        if (pending_.erase(reply.number) != 0 && reply.number == nextRequest_ - 1) {
            feedback_ = reply.status;
        }
        if (reply.inventory.revision > inventory_.revision) inventory_ = reply.inventory;
    }

    void receive(const WorldView& snapshot) {
        if (snapshot.revision > world_.revision) world_ = snapshot;
    }

    void receive(const PickupEvent& event) {
        if (event.revision <= joinedAt_ || !played_.insert(event.revision).second) return;
        sounds_.push_back(event.item); // Output for the audio/FX layer, including position.
    }

    unsigned hudCount(ItemKind kind) const { return inventory_.count(kind); }
    bool waiting(RequestId id) const { return pending_.count(id) != 0; }
    std::optional<PickupStatus> feedback() const { return feedback_; }
    bool visible(EntityId id) const { return world_.items.count(id) != 0; }
    const std::vector<ItemView>& sounds() const { return sounds_; }

private:
    WorldView world_;
    InventoryView inventory_;
    Revision joinedAt_;
    RequestId nextRequest_ = 1;
    std::set<RequestId> pending_;
    std::optional<PickupStatus> feedback_;
    std::set<Revision> played_;
    std::vector<ItemView> sounds_;
};

} // namespace pickup
