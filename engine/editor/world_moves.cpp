#include "world_document.h"
#include <algorithm>
#include <stdexcept>

namespace {
[[noreturn]] void reject(const QString& message) { throw std::runtime_error(message.toStdString()); }
}

// Each involved stack marks the same move. Only WorldDocument advances these
// markers, together, after checking that no later edit would be crossed.
class WorldDocument::MoveMarker final : public QUndoCommand {
public:
    explicit MoveMarker(std::shared_ptr<Move> action)
        : QUndoCommand(QObject::tr("Move objects between submaps")), move(std::move(action)) {}
    std::shared_ptr<Move> move;
};

void WorldDocument::moveObjects(const QStringList& objects, const QString& destination) {
    if (token_) reject("Finish the current edit before moving objects.");
    auto move = std::make_shared<Move>();
    move->destination = destination;
    for (const auto& key : objects) {
        const auto source = owner(key);
        if (phase(source) != Ready) reject("Only objects in a loaded, editable submap can be moved.");
        if (source == destination) continue;
        move->sources.insert(key, source);
        move->participants.insert(source);
    }
    if (move->sources.isEmpty()) return;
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
            if (loadError) loadError(QString::fromUtf8(e.what()));
            notify();
        }
    }
}

void WorldDocument::finishMove(const std::shared_ptr<Move>& move) {
    for (const auto& id : move->participants)
        if (phase(id) != Ready) reject("Move cancelled: a submap became unavailable.");
    for (auto it = move->sources.cbegin(); it != move->sources.cend(); ++it)
        if (owner(it.key()) != it.value()) reject("Move cancelled: the source object changed submap or was removed.");

    for (const auto& id : move->participants)
        states_.at(id).doc->stack().push(new MoveMarker(move));
    applyMove(*move, true);
    setActive(move->destination);
    notify();
}

void WorldDocument::applyMove(const Move& move, bool forward) {
    for (auto it = move.sources.cbegin(); it != move.sources.cend(); ++it) {
        const auto& key = it.key();
        const auto& from = forward ? it.value() : move.destination;
        const auto& to = forward ? move.destination : it.value();
        auto& source = states_.at(from);
        auto& target = states_.at(to);
        target.doc->records_.insert(key, source.doc->records_.take(key));
        source.visible.remove(key);
        target.visible.insert(key);
        owners_[key] = to;
    }
    // A transfer and any overlapping transfers must publish all affected files together.
    QSet<QString> linked = move.participants;
    for (const auto& id : move.participants) linked.unite(saveTogether_.value(id));
    const bool pending = std::any_of(linked.begin(), linked.end(), [this](const auto& id) { return modified(id); });
    for (const auto& id : linked) {
        if (pending) saveTogether_[id] = linked;
        else saveTogether_.remove(id);
    }
    if (changed) changed(move.sources.keys());
}

void WorldDocument::stepHistory(bool forward) {
    auto command = [forward](const QUndoStack& stack) -> const QUndoCommand* {
        const int index = stack.index() - (forward ? 0 : 1);
        return index >= 0 && index < stack.count() ? stack.command(index) : nullptr;
    };
    auto& activeStack = states_.at(active_).doc->stack();
    const auto* marker = dynamic_cast<const MoveMarker*>(command(activeStack));
    if (!marker) {
        if (forward) activeStack.redo(); else activeStack.undo();
    } else {
        const auto move = marker->move;
        for (const auto& id : move->participants) {
            const auto* peer = phase(id) == Ready ?
                dynamic_cast<const MoveMarker*>(command(states_.at(id).doc->stack())) : nullptr;
            if (!peer || peer->move != move) {
                if (loadError) {
                    if (resolveName(id).isEmpty()) loadError(QObject::tr("The move includes a submap removed from this world."));
                    else loadError(QObject::tr("Check the edit history of %1. The move must be the next command in every participating submap.").arg(ref(id).name));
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
