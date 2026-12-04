#include "client.hpp"
#include "server.hpp"

#include <iostream>
#include <stdexcept>

using namespace pickup;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void runDemo() {
    constexpr PlayerId annaId = 101, borisId = 202;
    World world({{annaId, {{0, 0}}}, {borisId, {{1, 0}}}});
    const EntityId battery = world.spawn({ItemKind::Battery, {1, 1}});
    const EntityId spare = world.spawn({ItemKind::Battery, {0, 1}});
    const EntityId keycard = world.spawn({ItemKind::Keycard, {1, 0}});
    Server server(world);
    auto a = server.connect(annaId);
    auto b = server.connect(borisId);
    Client anna(a.initial), boris(b.initial);

    // Input / targeting: both clients still see the same pickup.
    const auto requestA = anna.pressUse(battery).value();
    const auto requestB = boris.pressUse(battery).value();
    check(anna.waiting(requestA.number) && anna.hudCount(ItemKind::Battery) == 0,
          "input should mark the request pending without granting a battery");
    std::cout << "1. Use: Anna and Boris target item " << battery
              << "; Anna's inventory HUD before reply = " << anna.hudCount(ItemKind::Battery) << '\n';

    // In-memory transport: A reaches the world thread first in this run.
    const Dispatch first = server.handle(a.id, requestA);
    const Dispatch second = server.handle(b.id, requestB);
    check(first.toRequester.status == PickupStatus::Collected && first.toObservers.has_value(),
          "first valid request should collect the item");
    check(second.toRequester.status == PickupStatus::Unavailable && !second.toObservers,
          "second player should see an unavailable item");
    std::cout << "2. World: collected by Anna; unavailable for Boris.\n";

    // Private replies update each HUD; the shared snapshot removes the item from view.
    anna.receive(first.toRequester);
    boris.receive(second.toRequester);
    const WorldView afterPickup = server.snapshot();
    anna.receive(afterPickup);
    boris.receive(afterPickup);
    check(!anna.visible(battery) && !boris.visible(battery), "item should disappear for both");
    check(!anna.waiting(requestA.number) && !boris.waiting(requestB.number), "pending replies");
    check(anna.feedback() == PickupStatus::Collected && boris.feedback() == PickupStatus::Unavailable,
          "HUD should report success or refusal to the player who pressed Use");
    check(anna.hudCount(ItemKind::Battery) == 1 && boris.hudCount(ItemKind::Battery) == 0,
          "inventory must change only for the winner");
    std::cout << "3. HUD: Anna = " << anna.hudCount(ItemKind::Battery)
              << ", Boris = " << boris.hudCount(ItemKind::Battery) << '\n';

    // FX can arrive after removal, and the same event can arrive twice.
    const PickupEvent fx = first.toObservers.value();
    anna.receive(fx);
    anna.receive(fx);
    boris.receive(fx);
    check(anna.sounds().size() == 1 && boris.sounds().size() == 1, "duplicate FX");
    check(anna.sounds().front().position.x == 1 && anna.sounds().front().position.y == 1,
          "audio should use the position captured before removal");

    // Replayed command and out-of-order state must neither grant nor undo a pickup.
    const auto next = server.handle(a.id, anna.pressUse(spare).value());
    anna.receive(next.toRequester);
    const auto retry = server.handle(a.id, requestA);
    anna.receive(retry.toRequester);
    anna.receive(a.initial.world);
    check(retry.toRequester.status == PickupStatus::Collected && !retry.toObservers,
          "retry should return the original success without publishing another event");
    check(anna.hudCount(ItemKind::Battery) == 2 && !anna.visible(battery),
          "old private or public snapshots must not roll the client back");
    check(world.inventory(annaId).count(ItemKind::Battery) == 2, "duplicate server grant");

    // A new connection gets current state, a fresh request space, and no historical sounds.
    server.disconnect(a.id);
    auto rejoined = server.connect(annaId);
    Client returning(rejoined.initial);
    returning.receive(fx);
    check(!returning.visible(battery) && !returning.visible(spare) && returning.sounds().empty(),
          "late join must display current state without replaying sounds");
    check(returning.hudCount(ItemKind::Battery) == 2, "join should restore own inventory");
    const auto newRequest = returning.pressUse(keycard).value();
    check(newRequest.number == requestA.number, "request numbers restart per connection");
    returning.receive(server.handle(rejoined.id, newRequest).toRequester);
    check(returning.hudCount(ItemKind::Keycard) == 1, "reconnect must not reuse old replies");
    std::cout << "4. Retry, reordered state, FX after removal, reconnect: passed.\n";
}

void checkRefusals() {
    Player player{{0, 0}};
    for (unsigned i = 0; i < 3; ++i) player.inventory.tryAdd(ItemKind::Battery);
    const Revision inventoryBefore = player.inventory.view().revision;
    World world({{1, player}});
    const auto far = world.spawn({ItemKind::Keycard, {5, 0}});
    const auto locked = world.spawn({ItemKind::Keycard, {0, 0}, true});
    const auto full = world.spawn({ItemKind::Battery, {0, 0}});
    const Revision before = world.view().revision;
    check(world.take(1, far).status == PickupStatus::OutOfReach, "range rule");
    check(world.take(1, locked).status == PickupStatus::Locked, "lock rule");
    check(world.take(1, full).status == PickupStatus::InventoryFull, "stack capacity rule");
    check(world.view().revision == before && world.view().items.size() == 3, "refusal changed world");
    check(world.inventory(1).count(ItemKind::Battery) == 3 && world.inventory(1).revision == inventoryBefore,
          "refusal changed inventory");
    std::cout << "5. Out of reach, locked, full inventory: refused without mutation.\n";
}

int main() {
    try {
        runDemo();
        checkRefusals();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
}
