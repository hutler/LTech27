#pragma once
#include "gameplay_frame.h"
#include "json.hpp"
namespace gameplay {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(EnemyView,target,mode,since,strikes,victim,strikeTick)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PlacementView,id,role,hp,visible,guid,classname,model,title,origin,yaw,enemy)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Frame,placements,focus,equipped,weaponModel,rounds,shot,playerHp)
}

