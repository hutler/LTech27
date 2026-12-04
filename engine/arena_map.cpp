#include "wiScene.h"
#include <cstdio>

void authorArena(wi::scene::Scene& s) {
    using namespace DirectX;
    using namespace wi::scene;
    unsigned placement = 0;
    auto tag = [&](wi::ecs::Entity id, const char* type, const char* shape) -> MetadataComponent& {
        auto& m = s.metadatas.Create(id);
        char guid[40];
        std::snprintf(guid, sizeof(guid), "d68801ab-4868-4660-94c3-%012x", ++placement);
        m.string_values.set("game.guid", guid);
        m.string_values.set("game.type", type);
        m.string_values.set("game.collider", shape);
        return m;
    };
    const XMFLOAT4 slate{.18f, .24f, .28f, 1}, brass{.76f, .37f, .12f, 1}, stone{.32f, .35f, .34f, 1};
    auto cube = [&](const char* name, XMFLOAT3 center, XMFLOAT3 half, XMFLOAT4 color) {
        const auto id = s.Entity_CreateCube(name);
        auto* t = s.transforms.GetComponent(id);
        t->Scale(half);
        t->Translate(center);
        t->UpdateTransform();
        s.materials.GetComponent(id)->SetBaseColor(color);
        return id;
    };
    auto solid = [&](const char* name, XMFLOAT3 pos, XMFLOAT3 half, XMFLOAT4 color) {
        tag(cube(name, pos, half, color), "StaticBox", "box");
    };
    auto marker = [&](const char* name, XMFLOAT3 pos, const char* type) -> MetadataComponent& {
        const auto id = wi::ecs::CreateEntity();
        s.names.Create(id).name = name;
        auto& t = s.transforms.Create(id);
        t.Translate(pos);
        t.UpdateTransform();
        return tag(id, type, "none");
    };
    solid("Foundry floor", {0, -.55f, 0}, {14, .55f, 16}, stone);
    solid("West wall", {-14, 2.4f, 0}, {.4f, 2.4f, 16}, slate);
    solid("East wall", {14, 2.4f, 0}, {.4f, 2.4f, 16}, slate);
    solid("Front wall", {0, 2.4f, -16}, {14, 2.4f, .4f}, slate);
    solid("Rear wall", {0, 2.4f, 16}, {14, 2.4f, .4f}, slate);
    for (float x : {-7.f, 7.f}) {
        solid("Raised gallery", {x, .63f, 4}, {2, .63f, 3.8f}, slate);
        for (int i = 0; i < 4; ++i) {
            const float top = .25f * (i + 1);
            solid("Gallery stair", {x, top * .5f, -1.7f + i * .54f}, {1.35f, top * .5f, .28f}, stone);
        }
        solid("Pillar", {x, 2.7f, 9}, {.8f, 2.7f, .8f}, brass);
        solid("Barricade", {x, 1.05f, -7}, {1.25f, 1.05f, .6f}, slate);
    }
    for (float x : {-13.55f, 13.55f})
        for (float z : {-11.f, -4.f, 3.f, 10.f})
            cube("Furnace band", {x, 2.7f, z}, {.055f, 1.0f, .26f}, {1, .36f, .055f, 1});
    for (float x : {-2.f, 2.f})
        solid("Gate pier", {x, 1.6f, 12}, {.45f, 1.6f, .46f}, brass);
    solid("Gate lintel", {0, 3.4f, 12}, {2.5f, .25f, .46f}, slate);
    tag(cube("Gallery gate", {0, 1.5f, 12}, {1.6f, 1.5f, .25f}, slate), "Door", "box")
        .float_values.set("game.travel", 4);
    tag(cube("Supply cell", {3, .45f, -8}, {.26f, .45f, .26f}, {.34f, .78f, .24f, 1}), "PickupItem",
        "trigger_box")
        .string_values.set("game.definition", "battery.v1");
    tag(cube("Metal crate", {-10, 1, -1}, {.8f, .8f, .8f}, brass), "DynamicBox", "box");
    marker("Player start", {0, 1.75f, -12}, "SpawnPoint");
    marker("Grunt start", {-3, 0, -1}, "EnemySpawn").string_values.set("game.definition", "grunt");
    marker("Ogre start", {6, 1.27f, 4}, "EnemySpawn").string_values.set("game.definition", "ogre");
    marker("Shambler start", {-5, 0, 10}, "EnemySpawn").string_values.set("game.definition", "shambler");
    s.Entity_CreateLight("Furnace", {0, 8, 2}, {1, .67f, .38f}, 450, 38);
    s.Entity_CreateLight("Sky light", {-6, 7, -9}, {.50f, .74f, 1}, 270, 30);
    auto& w = s.weathers.Create(wi::ecs::CreateEntity());
    w.ambient = {.26f, .26f, .28f};
    w.horizon = {.18f, .23f, .25f};
    w.zenith = {.07f, .13f, .19f};
}
