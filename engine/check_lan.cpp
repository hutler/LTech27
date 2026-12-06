#include "check_lan.h"
#include <sstream>
#include <iomanip>
#include <fstream>
#include <cmath>

namespace fs = std::filesystem;
namespace {
void require(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
room::WalkInput look(DirectX::XMFLOAT3 from, DirectX::XMFLOAT3 to, float forward = 0) {
    float x = to.x - from.x, z = to.z - from.z;
    return {forward, 0, std::atan2(x, z), std::atan2(to.y - from.y, std::hypot(x, z))};
}
unsigned readTick(const fs::path& file) {
    unsigned tick = 0;
    std::ifstream(file) >> tick;
    return tick;
}
} // namespace
bool LanPlaythrough::waiting() const { return role_ == "late" && !fs::exists(dir_ / "moving"); }

room::WalkInput LanPlaythrough::drive(lan::Client& net, const room::RoomMap& map) {
    const auto* f = net.frame();
    if (!f)
        return {};
    if (!id_) {
        id_ = f->player;
        firstStep_ = f->doorStep;
        epoch_ = net.epoch();
        guid_ = map.first("PickupItem").guid;
    }
    require(id_ == f->player && epoch_ == net.epoch(), "unexpected player or map instance");
    if (f->tick - lastDiagnostic_ >= 60) {
        lastDiagnostic_ = f->tick;
        const auto text = "tick=" + std::to_string(f->tick) + " eye=" + std::to_string(f->eye.x) + "," +
                          std::to_string(f->eye.z) + " focus=" + f->focus +
                          " doorFocus=" + std::to_string(f->doorFocused) + " step=" + std::to_string(f->doorStep) +
                          " ack=" + std::to_string(f->acknowledged) + " battery=" + std::to_string(f->batteries);
        room::writeAtomic(dir_ / (role_ + ".state"), text);
    }
    if (restored_) {
        require(firstStep_ == room::doorCheckpointTick && !f->available.count(guid_) &&
                f->batteries == (id_ == 1 ? 1u : 0u), "invalid restored checkpoint or inventory");
        if (!retrySent_) { net.interact(guid_); retrySent_ = true; }
        if (f->acknowledged == 1) {
            require(!f->accepted, "collected battery was granted again after loading");
            retryDenied_ = true;
        }
        return look(f->eye, map.first("Door").position);
    }
    if (role_ == "late") {
        require(f->doorStep > 0 && f->batteries == 0 && !f->available.count(guid_), "bad late join snapshot");
        return {};
    }
    auto item = map.first("PickupItem").position;
    auto door = map.first("Door").position;
    if (!contested_) {
        auto point = item;
        point.x += role_ == "a" ? 0.74f : -0.74f;
        point.z -= 0.74f;
        if (!ready_ && std::hypot(point.x - f->eye.x, point.z - f->eye.z) > 0.20f)
            return look(f->eye, point, 1);
        if (!ready_ && f->focus == guid_) {
            ready_ = true;
            room::writeAtomic(dir_ / (role_ + ".ready"), std::to_string(f->tick));
        }
        const auto other = dir_ / (role_ == "a" ? "b.ready" : "a.ready");
        if (ready_ && fs::exists(other) &&
            f->tick >= std::max(readTick(other), readTick(dir_ / (role_ + ".ready"))) + 18) {
            net.interact(guid_);
            contested_ = true;
        }
        return look(f->eye, item);
    }
    if (!resolved_) {
        if (f->acknowledged != 1)
            return look(f->eye, item);
        winner_ = f->accepted;
        require(f->batteries == (winner_ ? 1u : 0u) && !f->available.count(guid_),
                "contested pickup result inconsistent");
        resolved_ = true;
    }
    if (reloadTest_ && !retryDenied_) {
        if (!retrySent_) {
            net.interact(guid_);
            retrySent_ = true;
        }
        if (f->acknowledged != 2) return look(f->eye, item);
        require(!f->accepted && f->batteries == (winner_ ? 1u : 0u) && !f->available.count(guid_),
                "fresh retry duplicated the battery");
        retryDenied_ = true;
    }
    auto point = door;
    point.x += winner_ ? 0.57f : -0.57f;
    point.z -= 1.12f;
    if (!usedDoor_ && std::hypot(point.x - f->eye.x, point.z - f->eye.z) > 0.20f)
        return look(f->eye, point, 1);
    if (!usedDoor_ && f->doorFocused && (!winner_ || fs::exists(dir_ / "denied"))) {
        net.interact("door");
        usedDoor_ = true;
    }
    if (usedDoor_ && !rejoined_ && f->acknowledged == (reloadTest_ ? 3u : 2u)) {
        require(f->accepted == winner_, "door permission inconsistent with private inventory");
        if (!winner_ && !fs::exists(dir_ / "denied"))
            room::writeAtomic(dir_ / "denied", "ok");
    }
    if (f->doorStep > 0 && f->doorStep < room::doorTravelTicks)
        moved_ = true;
    if (winner_ && !rejoined_ && f->doorStep >= 18) {
        room::writeAtomic(dir_ / "moving", std::to_string(f->doorStep));
        resumeAt_ = f->doorStep;
        rejoined_ = true;
        net.reconnect();
        return {};
    }
    if (winner_ && rejoined_ && !resumeStep_) {
        require(f->acknowledged == 0 && f->batteries == 1 && f->doorStep >= resumeAt_ &&
                    !f->available.count(guid_),
                "reconnect lost player, private inventory or world phase");
        resumeStep_ = f->doorStep;
    }
    return look(f->eye, door);
}

bool LanPlaythrough::presented(const lan::Frame& f, float doorX, bool batteryVisible, unsigned heard,
                               const std::wstring& inventory, bool patrolMatches) {
    if (!id_)
        return false;
    require(std::abs(doorX - f.pose.door.x) < 0.0002f, "rendered door differs from network snapshot");
    require(batteryVisible == (f.available.count(guid_) != 0), "rendered pickup differs from snapshot");
    require(inventory == L"Батареи: " + std::to_wstring(f.batteries), "HUD differs from private inventory");
    require(patrolMatches && f.patrol.has_value(),"rendered NPC differs from authoritative position or facing");
    const auto& npc=*f.patrol;
    const bool waiting=npc.mode==room::PatrolMode::WaitingForDoor;
    sawPatrolWait_ |= waiting && f.doorStep==0 && npc.feet.z>2.46f;
    sawPatrolCross_ |= !waiting && npc.feet.z<1.53f;
    if (reloadTest_) {
        phases_.emplace(f.tick, f.doorStep);
        if (!observedForty_ && f.doorStep == room::doorCheckpointTick) {
            require(std::abs(doorX - .96f) < .0002f, "wrong visible door position at 40%");
            observedForty_ = true;
            room::writeAtomic(dir_ / (role_ + ".forty"), std::to_string(f.tick));
        }
    }
    if (!patrolTrace_.count(f.tick)) {
        std::ostringstream line;
        line<<std::setprecision(9)<<npc.guid<<' '<<npc.target<<' '<<npc.feet.x<<' '<<npc.feet.y<<' '
            <<npc.feet.z<<' '<<npc.yaw<<' '<<waiting;
        patrolTrace_.emplace(f.tick,line.str());
    }
    if (f.doorStep != room::doorTravelTicks || (!restored_ && !sawPatrolCross_))
        return false;
    if (restored_)
        require(observedForty_ && retryDenied_ && heard == 0, "restore replayed effects or missed the checkpoint");
    else if (role_ == "late")
        require(heard == 0 && firstStep_ > 0 && firstStep_ < room::doorTravelTicks,
                "invalid mid-motion late join");
    else {
        require(sawPatrolWait_,"client never observed the patrol waiting at the closed door");
        require(resolved_ && usedDoor_ && moved_ && heard == 1,
                "missing interaction, motion or duplicate pickup effect");
        if (winner_)
            require(rejoined_ && resumeStep_ >= resumeAt_ && resumeStep_ < room::doorTravelTicks,
                    "owner did not reconnect during motion");
    }
    require(std::abs(doorX - 2.4f) < 0.0002f, "door failed to open completely");
    auto report = "player=" + std::to_string(id_) + " batteries=" + std::to_string(f.batteries) +
                  " effects=" + std::to_string(heard) + " firstStep=" + std::to_string(firstStep_) +
                  " resumedStep=" + std::to_string(resumeStep_) + " finalStep=120";
    std::ostringstream trace;
    for (const auto& [tick,line]:patrolTrace_) trace<<tick<<' '<<line<<'\n';
    room::writeAtomic(dir_ / (role_ + ".patrol"),trace.str());
    if (reloadTest_) {
        require(retryDenied_ && observedForty_, "missing pickup retry or door checkpoint");
        std::ostringstream phases;
        for (auto [tick, phase] : phases_) phases << tick << ' ' << phase << '\n';
        room::writeAtomic(dir_ / (role_ + ".door"), phases.str());
    }
    room::writeAtomic(dir_ / (role_ + ".passed"), report + (restored_ ? " restored=1" : " patrolCrossed=1"));
    return true;
}
