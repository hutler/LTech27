#pragma once
#include "WickedEngine.h"
#include <chrono>

namespace episode {
class SpatialVoices {
    struct Voice {
        wi::audio::SoundInstance sound;
        DirectX::XMFLOAT3 point;
        unsigned tag = 0;
        bool started = false;
        std::chrono::steady_clock::time_point submitted;
    };
    std::vector<Voice> voices;
    wi::audio::SoundInstance3D space;
    size_t limit;
  public:
    explicit SpatialVoices(size_t capacity) : limit(capacity) {}
    void clear() { voices.clear(); }
    unsigned update(const wi::scene::CameraComponent& camera) {
        space.listenerPos = camera.Eye;
        using namespace DirectX;
        const auto front = XMVector3Normalize(XMLoadFloat3(&camera.At));
        auto right = XMVector3Cross(XMLoadFloat3(&camera.Up), front);
        if (XMVectorGetX(XMVector3LengthSq(right)) < .000001f)
            right = XMVector3Cross(XMVectorSet(1,0,0,0),front);
        XMStoreFloat3(&space.listenerFront, front);
        XMStoreFloat3(&space.listenerUp, XMVector3Normalize(XMVector3Cross(front,right)));
        space.emitterRadius = .25f;
        unsigned playedTags = 0;
        const auto now = std::chrono::steady_clock::now();
        for (auto it = voices.begin(); it != voices.end();) {
            const bool ended = wi::audio::IsEnded(&it->sound);
            const bool played = wi::audio::GetTotalSamplesPlayed(&it->sound) > 0;
            if (played) playedTags |= it->tag;
            it->started |= !ended || played;
            // XAudio reports "ended" until its first buffer starts.
            if (ended && (it->started || now-it->submitted > std::chrono::seconds(1))) {
                it = voices.erase(it);
                continue;
            }
            space.emitterPos = it->point;
            wi::audio::Update3D(&it->sound, space);
            ++it;
        }
        return playedTags;
    }
    bool play(const wi::audio::Sound& clip, DirectX::XMFLOAT3 point, float volume, unsigned tag) {
        if (!clip.IsValid()) return false;
        Voice v;
        if (!wi::audio::CreateSoundInstance(&clip, &v.sound)) return false;
        if (voices.size() >= limit) voices.erase(voices.begin());
        v.tag = tag;
        v.submitted = std::chrono::steady_clock::now();
        space.emitterPos = v.point = point;
        wi::audio::SetVolume(volume, &v.sound);
        wi::audio::Update3D(&v.sound, space);
        wi::audio::Play(&v.sound);
        voices.push_back(std::move(v));
        return true;
    }
};
}
