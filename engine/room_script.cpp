#include "room_script.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace room {
namespace {
template<class F, class R, class... A>
R roomDecision(const F& rule, R fallback, A... args) {
    try {
        return rule(args...);
    } catch (const std::runtime_error& e) {
        std::fprintf(stderr, "Room script: %s\n", e.what());
        return fallback;
    }
}
}
RoomScript::RoomScript(std::filesystem::path file)
    : module_(file.empty() ? script::binaryDirectory() / "scripts/objects.das" : file,
              {&pickup_, &use_, &tick_}, "Room","classes",true) {}

pickup::PickupDecision RoomScript::pickupUse(bool locked, float distanceSq, float reach, bool focused, int space) const {
    const auto [status, amount] = roomDecision(pickup_, script::Int2{int(pickup::PickupStatus::Unavailable), 0}, locked, distanceSq, reach, focused, space);
    if (status == int(pickup::PickupStatus::Collected) && amount > 0 && amount <= space)
        return {pickup::PickupStatus::Collected, static_cast<unsigned>(amount)};
    if (status > 0 && status <= int(pickup::PickupStatus::NotInSight))
        return {static_cast<pickup::PickupStatus>(status), 0};
    return {pickup::PickupStatus::Unavailable, 0};
}

bool RoomScript::doorUse(bool active, bool focused, unsigned batteries) const {
    return roomDecision(use_, false, active, focused, batteries);
}
float RoomScript::doorTick(bool active, float phase, float fullTravel) const {
    const float next = roomDecision(tick_, phase, active, phase, fullTravel);
    return std::isfinite(next) && next >= phase && next <= fullTravel ? next : phase;
}
}
