#pragma once

#include "protocol.hpp"
#include "world.hpp"

namespace pickup {

struct Dispatch {
    PickupReply toRequester;
    std::optional<PickupEvent> toObservers;
};

struct OpenConnection {
    ConnectionId id;
    JoinSnapshot initial;
};

class Server {
public:
    explicit Server(World& world) : world_(world) {}

    OpenConnection connect(PlayerId authenticatedPlayer) {
        JoinSnapshot initial{world_.view(), world_.inventory(authenticatedPlayer)};
        const ConnectionId id = nextConnection_++;
        sessions_.emplace(id, Session{authenticatedPlayer, {}});
        return {id, std::move(initial)};
    }

    void disconnect(ConnectionId peer) { sessions_.erase(peer); }
    std::optional<PlayerId> playerFor(ConnectionId peer) const {
        auto it = sessions_.find(peer);
        if (it == sessions_.end()) return std::nullopt;
        return it->second.player;
    }

    // Called in dequeue order by the single world thread. Peer comes from the connection.
    Dispatch handle(ConnectionId peer, PickupRequest request, std::optional<EntityId> focused = std::nullopt) {
        Session& session = sessions_.at(peer);
        auto [slot, firstDelivery] = session.replies.try_emplace(request.number);
        if (!firstDelivery) {
            if (slot->second.target == request.target) return {slot->second.reply, std::nullopt};
            return {{request.number, PickupStatus::Unavailable, world_.inventory(session.player)}, std::nullopt};
        }

        const TakeResult result = world_.take(session.player, request.target, focused);
        slot->second = {request.target, {request.number, result.status, world_.inventory(session.player)}};
        return {slot->second.reply, result.event};
    }

    WorldView snapshot() const { return world_.view(); }

private:
    struct CachedReply {
        EntityId target;
        PickupReply reply;
    };
    struct Session {
        PlayerId player;
        std::map<RequestId, CachedReply> replies;
    };

    World& world_;
    ConnectionId nextConnection_ = 1;
    std::map<ConnectionId, Session> sessions_;
};

} // namespace pickup
