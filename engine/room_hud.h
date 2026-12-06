#pragma once
#include "WickedEngine.h"
#include "arena/protocol.h"
#include "gameplay_frame.h"
#include <filesystem>

class RoomHud {
public:
    void load(wi::RenderPath3D& path, const std::filesystem::path& audioPath);
    void update(const wi::Canvas& canvas, unsigned batteries, bool pickup, bool door, bool paused,
        const std::wstring& status);
    void stopPickup();
    void gameplayStatus(const gameplay::Frame&,bool paused);
    void arenaStatus(const arena::Frame& frame,bool paused);
    void playPickup(DirectX::XMFLOAT3 emitter, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 look);
    bool audioReady() const { return voice_.IsValid(); }
    unsigned plays() const { return plays_; }
    uint64_t playedSamples() const { return wi::audio::GetTotalSamplesPlayed(&voice_); }
    bool promptVisible() const { return !prompt_.IsHidden(); }
    const std::wstring& inventoryText() const { return inventory_.text; }
private:
    wi::SpriteFont inventory_, reticle_, prompt_, controls_;
    wi::audio::Sound chime_;
    wi::audio::SoundInstance voice_;
    unsigned plays_ = 0;
};
