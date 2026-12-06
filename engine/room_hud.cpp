#include "room_hud.h"

namespace {
constexpr const wchar_t* weaponNames[] = {L"Шотган", L"Нейлган", L"Гранатомёт", L"Ракетница"};
}

void RoomHud::load(wi::RenderPath3D& path, const std::filesystem::path& audioPath) {
    for (auto* label : {&inventory_, &reticle_, &prompt_, &controls_}) {
        label->params.shadowColor = wi::Color(10,18,22,245);
        label->params.shadow_offset_x = 1;
        label->params.shadow_offset_y = 1;
        path.AddFont(label);
    }
    inventory_.params.size = 23;
    inventory_.params.posX = 22;
    inventory_.params.posY = 16;
    // Queue HUD glyphs before the first changing counter or newly equipped weapon is drawn.
    wi::font::TextSize(L"HP 0123456789 Волна Фраги", inventory_.params);
    for (const auto* name : weaponNames) wi::font::TextSize(name, inventory_.params);
    reticle_.SetText(L"+");
    reticle_.params.size = 22;
    reticle_.params.h_align = reticle_.params.v_align = wi::font::WIFALIGN_CENTER;
    prompt_.SetText(L"[E]  Подобрать батарею");
    prompt_.params.size = 20;
    prompt_.params.h_align = wi::font::WIFALIGN_CENTER;
    prompt_.SetHidden();
    controls_.params.size = 15;
    controls_.params.posX = 22;
    controls_.params.v_align = wi::font::WIFALIGN_BOTTOM;
    if (wi::audio::CreateSound(audioPath.u8string(), &chime_) && wi::audio::CreateSoundInstance(&chime_, &voice_))
        wi::audio::SetVolume(0.65f, &voice_);
    else
        wilog_warning("Pickup sound unavailable: %s", audioPath.u8string().c_str());
}

void RoomHud::update(const wi::Canvas& canvas, unsigned batteries, bool pickup, bool door, bool paused,
                     const std::wstring& status) {
    const bool focused = pickup || door;
    if (focused) prompt_.SetText(pickup ? L"[E]  Подобрать батарею" :
        batteries ? L"[E]  Открыть дверь" : L"Для двери нужна батарея");
    inventory_.SetText(L"Батареи: " + std::to_wstring(batteries));
    reticle_.params.posX = prompt_.params.posX = 0.5f * canvas.GetLogicalWidth();
    reticle_.params.posY = 0.5f * canvas.GetLogicalHeight();
    reticle_.params.color = focused ? wi::Color(193,255,124,255) : wi::Color::White();
    prompt_.params.posY = reticle_.params.posY + 22;
    prompt_.SetHidden(!focused || paused);
    reticle_.SetHidden(paused);
    controls_.params.posY = canvas.GetLogicalHeight() - 13;
    if (!status.empty()) controls_.SetText(status);
    else controls_.SetText(paused ? L"Пауза  ·  Пробел — продолжить" : L"WASD — ходьба    F5 / F9 — сохранить / загрузить    F8 — дверь на 40%");
}

void RoomHud::stopPickup() { if (voice_.IsValid()) wi::audio::Stop(&voice_); }

void RoomHud::arenaStatus(const arena::Frame& frame,bool paused) {
    const auto& p=frame.self;
    const size_t slot=static_cast<size_t>(p.weapon);
    inventory_.SetText(L"HP "+std::to_wstring(p.hp)+L"    "+weaponNames[slot]+L"  "+std::to_wstring(p.ammo.at(slot))+
        L"    Волна "+std::to_wstring(frame.wave)+L"    Фраги "+std::to_wstring(p.frags));
    if(!p.hp) {
        prompt_.SetHidden(false);prompt_.SetText(L"Возрождение через "+std::to_wstring((p.respawnIn+59)/60));
        reticle_.SetHidden();
    }
    controls_.SetText(paused ? L"P — продолжить" : L"WASD — движение    Пробел — прыжок    1–4 — оружие    ЛКМ — огонь    P — пауза / курсор");
}

void RoomHud::playPickup(DirectX::XMFLOAT3 emitter, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 look) {
    if (!voice_.IsValid()) return;
    wi::audio::SoundInstance3D sound;
    sound.emitterPos = emitter;
    sound.listenerPos = eye;
    sound.listenerFront = look;
    const auto front = DirectX::XMLoadFloat3(&look);
    const auto right = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(DirectX::XMVectorSet(0,1,0,0), front));
    DirectX::XMStoreFloat3(&sound.listenerUp, DirectX::XMVector3Cross(front, right));
    wi::audio::Stop(&voice_);
    wi::audio::Update3D(&voice_, sound);
    wi::audio::Play(&voice_);
    ++plays_;
}
void RoomHud::gameplayStatus(const gameplay::Frame& f,bool paused) {
    std::wstring text=f.equipped.empty()?L"Без оружия":std::wstring(f.equipped.begin(),f.equipped.end())+L"   "+std::to_wstring(f.rounds);
    text=L"HP "+std::to_wstring(f.playerHp)+L"    "+text;
    for(const auto& p:f.placements) if(p.role==3) {
        text+=L"     "+std::wstring(p.title.begin(),p.title.end())+L"   "+std::to_wstring(p.hp)+L" HP";
        if (p.enemy.mode==gameplay::Dead) text+=L" · повержен";
        else if (p.enemy.target) text+=L" → игрок "+std::to_wstring(p.enemy.target);
    }
    inventory_.SetText(text);
    if (!paused) controls_.SetText(L"WASD — движение    E — подобрать    ЛКМ / F — огонь");
    if(!paused && !f.focus.empty()) {
        for(const auto& p:f.placements) if(p.guid==f.focus) prompt_.SetText(L"[E]  "+std::wstring(p.title.begin(),p.title.end()));
        prompt_.SetHidden(false);
    }
}
