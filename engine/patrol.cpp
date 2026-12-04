#include "patrol.h"
#include <algorithm>
#include <cmath>

namespace room {
Patrol::Patrol(PhysicsRoom& physics, const RoomMap& map, const Placement& spawn, const PatrolView* saved) {
    for (size_t i=0; i<points_.size(); ++i) {
        const auto it=std::find_if(map.objects.begin(),map.objects.end(),[&](const Placement& p){return p.guid==spawn.route[i];});
        if (it==map.objects.end()) throw std::runtime_error("Patrol waypoint missing");
        points_[i]=*it;
    }
    if (saved) {
        state=*saved;
        target_=state.target==points_[1].guid ? 1 : 0;
        if (state.guid!=spawn.guid || state.target!=points_[target_].guid) throw std::runtime_error("Invalid saved patrol route");
    } else {
        state.guid=spawn.guid;
        state.feet=spawn.position;
        state.target=points_[0].guid;
        const auto forward=DirectX::XMVector3Rotate(DirectX::XMVectorSet(0,0,1,0),DirectX::XMLoadFloat4(&spawn.rotation));
        state.yaw=std::atan2(DirectX::XMVectorGetX(forward),DirectX::XMVectorGetZ(forward));
    }
    body=physics.addCharacter(state.feet);
}

void Patrol::steer(PhysicsRoom& physics) {
    auto target=points_[target_].position;
    if (std::hypot(target.x-state.feet.x,target.z-state.feet.z)<0.10f) {
        target_=1-target_;
        target=points_[target_].position;
        state.target=points_[target_].guid;
    }
    const float dx=target.x-state.feet.x, dz=target.z-state.feet.z;
    const float distance=std::hypot(dx,dz);
    state.yaw=std::atan2(dx,dz);
    const float clearance=physics.distanceToDoor(body,target);
    if (clearance<=0.4f || (state.mode==PatrolMode::WaitingForDoor && std::isfinite(clearance))) {
        state.mode=PatrolMode::WaitingForDoor;
        physics.walk(body,{});
    } else {
        state.mode=PatrolMode::Walking;
        if (distance>0.0001f) physics.walk(body,{dx/distance,0,dz/distance},1.6f);
        else physics.walk(body,{});
    }
}
}
