#include "room_host.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
void check(bool pass, const char* message) {
    if (!pass) throw std::runtime_error(message);
}
room::WalkInput toward(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 target, float forward = 0) {
    const float x = target.x-eye.x, z = target.z-eye.z;
    return {forward, 0, std::atan2(x,z), std::atan2(target.y-eye.y, std::hypot(x,z))};
}
}

void checkPickup(const room::RoomMap& map) {
    using pickup::PickupStatus;
    const auto item = map.first("PickupItem");
    room::RoomHost host(map);
    auto peer = host.join();
    const auto id = host.pickups().front().id;
    auto send = [&](pickup::RequestId number, pickup::EntityId target) { return host.use(peer.id, {number, target}); };
    host.step(toward(host.eye(), item.position));
    check(send(1,id).toRequester.status == PickupStatus::OutOfReach, "distant request accepted");
    check(send(2,id+100).toRequester.status == PickupStatus::Unavailable, "unknown target accepted");
    for (int i=0; i<180 && !host.focus(); ++i) host.step(toward(host.eye(), item.position, 1));
    check(host.focus() == id, "walking and aiming did not focus the battery");
    auto away = toward(host.eye(), item.position);
    away.yaw += DirectX::XM_PI;
    host.step(away);
    check(send(3,id).toRequester.status == PickupStatus::NotInSight, "request behind player accepted");
    host.step(toward(host.eye(), item.position));
    auto first = send(4,id);
    check(first.toRequester.status == PickupStatus::Collected && first.toObservers.has_value(), "pickup failed");
    check(host.focus() == 0 && host.snapshot().items.count(id) == 0, "collected trigger still selectable");
    auto retry = send(4,id);
    auto stale = send(5,id);
    check(retry.toRequester.status == PickupStatus::Collected && !retry.toObservers, "retry emitted another pickup");
    check(stale.toRequester.status == PickupStatus::Unavailable && !stale.toObservers, "stale target accepted");
    check(first.toRequester.inventory.count(pickup::ItemKind::Battery) == 1 &&
          retry.toRequester.inventory.revision == first.toRequester.inventory.revision &&
          stale.toRequester.inventory.count(pickup::ItemKind::Battery) == 1, "duplicate inventory grant");
    const auto conflict = send(4,id+100);
    check(conflict.toRequester.status == PickupStatus::Unavailable && !conflict.toObservers,
        "same request number accepted a different target");

    // Same battery within reach, with an authored solid between the eye and the trigger.
    auto blocked = map;
    for (auto& p : blocked.objects) if (p.type == "SpawnPoint")
        p.position = {item.position.x, 1.75f, item.position.z - 1.1f};
    auto wall = map.first("StaticBox");
    wall.name = "Pickup occlusion test";
    wall.guid = "00000000-0000-4000-8000-000000000001";
    wall.position = {item.position.x, 1, item.position.z - 0.6f};
    wall.half = {1,1,0.06f};
    wall.rotation = {0,0,0,1};
    blocked.objects.push_back(wall);
    blocked.validate();
    room::RoomHost obstructed(blocked);
    auto other = obstructed.join();
    for (int i=0; i<90; ++i) obstructed.step(toward(obstructed.eye(), item.position, 1));
    check(obstructed.eye().z < wall.position.z - 0.25f, "walker crossed a solid");
    check(obstructed.use(other.id,{1,obstructed.pickups().front().id}).toRequester.status == PickupStatus::NotInSight,
        "pickup through a solid");
    std::puts("PASS: walk, solid collision, distance, occlusion, aim, unknown/stale target, same-request retry; batteries=1 events=1");
}
