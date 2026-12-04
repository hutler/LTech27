#pragma once
#include "lan.h"
#include <filesystem>
class ArenaPlaythrough {
  public:
    ArenaPlaythrough(std::string role, std::filesystem::path dir)
        : role_(std::move(role)), dir_(std::move(dir)) {}
    room::WalkInput drive(const lan::Frame* f);
    bool presented(const lan::Frame& f, bool models, const std::wstring& hud);
    const auto& directory() const { return dir_; }
    const auto& role() const { return role_; }
    bool evidence = false, passed = false;

  private:
    std::string role_;
    std::filesystem::path dir_;
    std::array<int, 4> initialAmmo_{};
    unsigned first_ = 0, switchAt_ = 0, slot_ = 0;
    float startY_ = 0, maxY_ = 0;
    bool sawShots_ = false, sawEffects_ = false, sawDamage_ = false;
    std::map<unsigned, std::string> trace_;
};
