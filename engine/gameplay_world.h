#pragma once
#include "game_script.h"
#include "gameplay_frame.h"
#include "room_physics.h"

namespace gameplay {
class World {
public:
    World(room::PhysicsRoom&, const std::filesystem::path& layout, const std::string& checkpoint = {},
          const std::filesystem::path& scripts = script::binaryDirectory() / "scripts/gameplay");
    std::string focus(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 aim) const;
    bool use(int player, const std::string& guid, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 aim);
    void fire(int player, unsigned tick, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 aim);
    struct PlayerBody { int id; wi::ecs::Entity body; DirectX::XMFLOAT3 eye; };
    void steerEnemies(unsigned tick,const std::vector<PlayerBody>&);
    int playerHealth(int player) const { return playerHp_(player); }
    void depart(int player) { leave_(player); }
    void poll();
    Frame view(int player) const;
    std::string save() const;
private:
    struct Placement { std::string guid, classname; Position origin; float yaw; int id; wi::ecs::Entity body{}; bool enemy=false; };
    room::PhysicsRoom& physics_;
    std::vector<Placement> placements_;
    script::Function<int,const char*> spawn_{"spawn"};
    script::Function<int> count_{"count_entities"};
    script::Function<std::string,int> name_{"class_name"}, title_{"title"}, model_{"model"};
    script::Function<script::Float4,int> shape_{"shape"};
    script::Function<script::Int4,int> state_{"state"};
    script::Function<bool,int> active_{"active"}, leave_{"depart"};
    script::Function<int,int> equipped_{"equipped"};
    script::Function<bool,int,int> use_{"use_pickup"}, hit_{"hit"};
    script::Function<script::Int2,int,int> begin_{"begin_shot"};
    script::Function<Position,int,int,Position> ray_{"shot_ray"};
    script::Function<script::Int4> shot_{"last_shot"};
    script::Function<bool,script::Int4> restoreShot_{"restore_shot"};
    script::Function<bool,int,script::Int4,bool> restoreEntity_{"restore_entity"};
    script::Function<bool,int> isEnemy_{"is_enemy"}, beginSense_{"enemy_begin"};
    script::Function<bool,int,int,Position,script::Float2> observe_{"enemy_observe"};
    script::Function<Position,int,int> steer_{"enemy_step"};
    script::Function<bool,int,int> die_{"enemy_died"}, restoreHp_{"restore_hp"};
    script::Function<script::Int4,int> brain_{"enemy_state"};
    script::Function<script::Int3,int> timing_{"enemy_timing"};
    script::Function<bool,int,script::Int4,script::Int3> restoreBrain_{"enemy_restore"};
    script::Function<int,int> playerHp_{"player_hp"};
    script::Function<int> woundCount_{"wound_count"};
    script::Function<script::Int2,int> wound_{"wound_at"};
    script::Module module_;
    void restore(const std::string&,bool loadPose);
};
}

