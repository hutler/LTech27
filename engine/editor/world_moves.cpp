#include "world_document.h"
#include <algorithm>
#include <stdexcept>

namespace {
[[noreturn]] void reject(const std::string& message) { throw std::runtime_error(message); }
}

// Each involved stack marks the same move. Only WorldDocument advances these
// markers, together, after checking that no later edit would be crossed.
class WorldDocument::MoveMarker final : public EditCommand {
public:
    explicit MoveMarker(std::shared_ptr<Move> action)
        : EditCommand("Move objects between submaps"), move(std::move(action)) {}
    std::shared_ptr<Move> move;
};

std::string WorldDocument::moveError(const ObjectIds& objects, const std::string& destination, bool& changes) const {
    changes = false;
    if (token_) return "Finish the current edit before moving objects.";
    for (const auto& key : objects) {
        const auto source = owner(key);
        if (phase(source) != Ready) return "Only objects in a loaded, editable submap can be moved.";
        changes |= source != destination;
    }
    if (changes && (phase(destination) == Missing || phase(destination) == Unloading || removing_.count(destination)))
        return "The destination submap is unavailable.";
    return {};
}
bool WorldDocument::canMoveObjects(const ObjectIds& objects, const std::string& destination) const {
    bool changes;
    return moveError(objects,destination,changes).empty() && changes;
}
void WorldDocument::moveObjects(const ObjectIds& objects, const std::string& destination) {
    bool changes;
    const auto error = moveError(objects,destination,changes);
    if (!error.empty()) reject(error);
    if (!changes) return;
    auto move = std::make_shared<Move>();
    move->destination = destination;
    for (const auto& key : objects) {
        const auto source = owner(key);
        if (source == destination) continue;
        move->sources.emplace(key, source);
        move->participants.insert(source);
    }
    move->participants.insert(destination);
    if (phase(destination) == Ready) {
        finishMove(move);
        return;
    }
    if (!load(destination)) reject("The destination submap is unavailable.");
    pendingMoves_.push_back(std::move(move));
    notify();
}

void WorldDocument::finishPendingMoves() {
    if (token_) return;
    for (auto it = pendingMoves_.begin(); it != pendingMoves_.end();) {
        const auto move = *it;
        if (phase(move->destination) == Loading) { ++it; continue; }
        it = pendingMoves_.erase(it);
        try {
            finishMove(move);
        } catch (const std::exception& e) {
            if (loadError) loadError(std::string(e.what()));
            notify();
        }
    }
}

void WorldDocument::finishMove(const std::shared_ptr<Move>& move) {
    for (const auto& id : move->participants)
        if (phase(id) != Ready) reject("Move cancelled: a submap became unavailable.");
    for (auto it = move->sources.cbegin(); it != move->sources.cend(); ++it)
        if (owner(it->first) != it->second) reject("Move cancelled: the source object changed submap or was removed.");

    for (const auto& id : move->participants)
        states_.at(id).doc->stack().push(std::make_unique<MoveMarker>(move));
    applyMove(*move, true);
    setActive(move->destination);
    notify();
}

void WorldDocument::applyMove(const Move& move, bool forward) {
    for (auto it = move.sources.cbegin(); it != move.sources.cend(); ++it) {
        const auto& key = it->first;
        const auto& from = forward ? it->second : move.destination;
        const auto& to = forward ? move.destination : it->second;
        auto& source = states_.at(from);
        auto& target = states_.at(to);
        target.doc->records_.insert(source.doc->records_.extract(key));
        source.visible.erase(key);
        target.visible.insert(key);
        owners_[key] = to;
    }
    // A transfer and any overlapping transfers must publish all affected files together.
    std::set<std::string> linked = move.participants;
    for (const auto& id : move.participants) {
        if (auto it = saveTogether_.find(id); it != saveTogether_.end())
            linked.insert(it->second.begin(),it->second.end());
    }
    const bool pending = std::any_of(linked.begin(), linked.end(), [this](const auto& id) { return modified(id); });
    for (const auto& id : linked) {
        if (pending) saveTogether_[id] = linked;
        else saveTogether_.erase(id);
    }
    if (changed) {
        ObjectIds ids;
        for (const auto& entry : move.sources) ids.push_back(entry.first);
        changed(ids);
    }
}

void WorldDocument::stepHistory(bool forward) {
    auto& activeStack = states_.at(active_).doc->stack();
    const auto* marker = dynamic_cast<const MoveMarker*>(activeStack.next(forward));
    if (!marker) {
        if (forward) activeStack.redo(); else activeStack.undo();
    } else {
        const auto move = marker->move;
        for (const auto& id : move->participants) {
            const auto* peer = phase(id) == Ready ?
                dynamic_cast<const MoveMarker*>(states_.at(id).doc->stack().next(forward)) : nullptr;
            if (!peer || peer->move != move) {
                if (loadError) {
                    if (resolveName(id).empty()) loadError("The move includes a submap removed from this world.");
                    else loadError("Check the edit history of "+ref(id).name+". The move must be the next command in every participating submap.");
                }
                return;
            }
        }
        for (const auto& id : move->participants) {
            auto& stack = states_.at(id).doc->stack();
            if (forward) stack.redo(); else stack.undo();
        }
        applyMove(*move, forward);
    }
    notify();
}
