#pragma once
#include "episode_host.h"
#include <cmath>
#include <sstream>

namespace episode {
// Walk the second player over actual E1M1 faces. Both headless and rendered checks use the same commands.
struct StepRoute {
    static constexpr unsigned endTick = 585;
    unsigned tick = 0, last = 0, surfaces = 0, actions = 0, count = 0;
    bool airborneStep = false, movingPlatform = false;
    std::ostringstream trace;
    void advance(Campaign& game) {
        ++tick;
        Input input;
        const bool libre = game.data().entities.front().get("ltech_source_map") == "lq_e0m1";
        const size_t platform = libre ? 2 : 188;
        auto place = [&](arena::Vec feet, arena::Vec observer) {
            game.relocate(1,observer);
            game.relocate(2,feet);
        };
        if (libre) {
            if (tick == 1 || tick == 280) place({-17.33f,-.95f,17.67f},{-15.1f,-.95f,16.9f});
            if (tick == 95) place({-40.64f,-.95f,21.83f},{-42.8f,-.95f,20.8f});
            if (tick == 190) place({-65,-1.7f,17.2f},{-66.5f,-1.95f,13});
            if (tick == 365) place({-34.29f,1.05f,30.75f},{-37,-.95f,29});
            if (tick == 440) place(arena::Vec{-4,.05f,7.65f}+game.view(1).offsets.at(platform),{-6.8f,-7,7});
            if (tick == 520) place({20,-8.55f,13},{16,-7,10});
        } else {
            if (tick == 1 || tick == 280) place({-91.17f,-2.46f,13.22f},{-88.9f,-2.46f,12});
            if (tick == 95) place({-48,-6.94f,8.62f},{-50.5f,-6.94f,7});
            if (tick == 190) place({-38.30f,-8.70f,6.40f},{-38.3f,-6.43f,4.4f});
            if (tick == 365) place({-17.75f,-4.70f,36.40f},{-20,-6.70f,35});
            if (tick == 440) {
                const auto o = game.view(1).offsets.at(platform);
                place(arena::Vec{-16,2.55f,24.25f}+o,{-18,-9.6f,23});
            }
            if (tick == 520) place({-88.88f,-3.65f,6.81f},{-89,-2.42f,10});
        }
        if ((tick >= 14 && tick < 53) || (tick >= 109 && tick < 144) || (tick >= 210 && tick < 279) ||
            (tick >= 377 && tick < 394) || (tick >= 453 && tick < 472)) input.walk.forward = .65f;
        if (tick >= 472 && tick < 499) input.walk.forward = -.65f;
        if (tick >= 284) input.walk.combat.jump = 1;
        if (libre && tick >= 252) {
            ++input.walk.combat.jump;
            input.swimUp = tick < 280;
        }
        game.command(2,input);
        game.step();
        const auto frame = game.view(2);
        for (const auto& event : frame.footsteps) {
            if (event.id <= last || event.player != 2) continue;
            last = event.id;
            ++count;
            surfaces |= 1u << unsigned(event.surface);
            actions |= 1u << unsigned(event.action);
            if (tick >= 284 && tick < 365 && event.action == FootAction::Step && !frame.motion.grounded)
                airborneStep = true;
            if (tick >= 440 && tick < 520 && event.surface == Surface::Metal &&
                std::abs(event.point.y-((libre ? 0.f : 2.5f)+frame.offsets.at(platform).y)) < .16f)
                movingPlatform = true;
            trace << tick << " player=" << event.player << " surface=" << int(event.surface)
                << " action=" << int(event.action) << " at=" << event.point.x << ',' << event.point.y << ','
                << event.point.z << '\n';
        }
    }
    void verify() const {
        constexpr unsigned materials = (1u<<unsigned(Surface::Metal)) | (1u<<unsigned(Surface::Stone)) |
            (1u<<unsigned(Surface::Wood)) | (1u<<unsigned(Surface::Water)) | (1u<<unsigned(Surface::Slime));
        if ((surfaces & materials) != materials || !(actions & (1u<<unsigned(FootAction::Land))) ||
            !(actions & (1u<<unsigned(FootAction::Enter))) || !(actions & (1u<<unsigned(FootAction::Exit))) ||
            airborneStep || !movingPlatform)
            throw std::runtime_error("Footstep route failed: surfaces=" + std::to_string(surfaces) +
                " actions=" + std::to_string(actions) + " platform=" + std::to_string(movingPlatform) + "\n" + trace.str());
    }
};
inline void verifySupportLookup() {
    Brush brush{{0,0,0},{1,0,1},{{0,0,0},{1,0,0},{1,0,1},{0,0,0},{1,0,1},{0,0,1}},
        {Surface::Metal,Surface::Stone}};
    auto verify = [&](arena::Vec point, Surface expected) {
        float tolerance = .13f;
        Surface result{};
        if (!brush.surfaceAt(point,tolerance,result) || result != expected)
            throw std::runtime_error("Incorrect material at adjacent BSP triangles");
    };
    verify({.51f,.01f,.49f},Surface::Metal);
    verify({.49f,.01f,.51f},Surface::Stone);
    brush.materials.clear(); // Version 1 levels carry geometry without material IDs.
    verify({.49f,.01f,.51f},Surface::Default);
}
}
