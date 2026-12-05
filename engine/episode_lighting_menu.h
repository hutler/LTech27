#pragma once
#include "WickedEngine.h"
#include <algorithm>
#include <cmath>

namespace episode {
struct LightingMenu {
    wi::gui::Window panel;
    wi::gui::Slider brightness, range, exposure;
    wi::gui::Button curve, parallax;
    bool pom = true;
    wi::renderer::Tonemap tone = wi::renderer::Tonemap::Reinhard;
    bool open() const { return panel.IsVisible(); }
    void setTone(wi::renderer::Tonemap value) {
        tone = value;
        curve.SetText(tone == wi::renderer::Tonemap::Reinhard ? "Тонмаппер   Reinhard" : "Тонмаппер   ACES");
    }
    void setParallax(bool enabled) {
        pom = enabled;
        parallax.SetText(pom ? "Параллакс (POM)   вкл" : "Параллакс (POM)   выкл");
    }
    void create(wi::gui::GUI& gui, wi::renderer::Tonemap initialTone) {
        panel.Create("E1M1   /   Освещение", wi::gui::Window::WindowControls::CLOSE);
        panel.SetSize({360, 253});
        panel.SetPos({18, 56});
        panel.SetColor(wi::Color(30, 32, 34, 235), wi::gui::IDLE);
        auto slider = [&](wi::gui::Slider& widget, const char* name, float y, float lo, float hi,
                          float value) {
            widget.Create(lo, hi, value, (hi - lo) * 100, name);
            widget.SetSize({190, 24});
            widget.SetPos({147, y});
            widget.OnSlide([&widget, lo, hi, value](const wi::gui::EventArgs& e) {
                widget.SetRange(lo, hi);
                widget.SetValue(std::isfinite(e.fValue) ? std::clamp(e.fValue, lo, hi) : value);
            });
            panel.AddWidget(&widget);
        };
        slider(brightness, "Яркость ламп ×", 16, 0, 3, 1);
        slider(range, "Дальность ×", 57, .25f, 3, 1);
        slider(exposure, "Экспозиция", 98, .25f, 4, 1.65f);
        curve.Create("Кривая");
        curve.SetSize({190, 29});
        curve.SetPos({147, 142});
        curve.OnClick([this](const wi::gui::EventArgs&) {
            setTone(tone == wi::renderer::Tonemap::Reinhard ? wi::renderer::Tonemap::ACES
                                                            : wi::renderer::Tonemap::Reinhard);
        });
        setTone(initialTone);
        panel.AddWidget(&curve);
        parallax.Create("Параллакс");
        parallax.SetSize({190, 29});
        parallax.SetPos({147, 177});
        parallax.OnClick([this](const wi::gui::EventArgs&) { setParallax(!pom); });
        setParallax(pom);
        panel.AddWidget(&parallax);
        gui.AddWidget(&panel);
        panel.SetVisible(false);
    }
};
} // namespace episode
