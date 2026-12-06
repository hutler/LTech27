#pragma once
#include <array>
#include <string>
#include <vector>
namespace gameplay {
using Position = std::array<float,3>;
enum EnemyMode { Idle, Chase, Windup, Recovery, Dead };
struct EnemyView {
    int target=0, mode=Idle, since=0, strikes=0, victim=0, strikeTick=0;
};
struct PlacementView {
    int id, role, hp;
    bool visible;
    std::string guid, classname, model, title;
    Position origin;
    float yaw;
    EnemyView enemy;
};
struct Frame {
    std::vector<PlacementView> placements;
    std::string focus, equipped, weaponModel;
    int rounds = 0, playerHp=100;
    std::array<int,4> shot{}; // serial, player, target handle, confirmed damage
};
}

