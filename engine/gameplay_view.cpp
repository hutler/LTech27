#include "gameplay_view.h"
#include <stdexcept>
using namespace wi::scene;
using namespace DirectX;
GameplayView::Model GameplayView::load(Scene& scene,const std::filesystem::path& directory,const std::string& model) {
    if (model.empty() || model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=model.npos)
        throw std::runtime_error("Invalid presentation asset");
    Model m;
    const auto path=directory/"models"/(model+".wiscene");
    m.asset=model;
    Scene asset;
    m.root=LoadModel(asset,path.u8string(),XMMatrixIdentity(),true);
    if (!m.root) throw std::runtime_error("Cannot load "+path.u8string());
    bool first=true;
    for (size_t i=0;i<asset.objects.GetCount();++i) {
        const auto id=asset.objects.GetEntity(i);
        m.meshes.push_back(id);
        const auto& bounds=asset.aabb_objects[i];
        if (first || bounds._min.y<m.bottom) m.bottom=bounds._min.y;
        first=false;
    }
    if(m.meshes.empty()) throw std::runtime_error("Presentation asset contains no mesh: "+model);
    if (asset.armatures.GetCount()) {
        for (size_t i=0;i<asset.animations.GetCount();++i) {
            const auto id=asset.animations.GetEntity(i);
            const auto* name=asset.names.GetComponent(id);
            if (name) m.clips.emplace(name->name,id);
            auto& clip=asset.animations[i];
            clip.Pause(); clip.amount=0; clip.last_update_time=clip.timer;
        }
    }
    scene.Merge(asset);
    return m;
}
void GameplayView::update(Scene& scene,const std::filesystem::path& directory,const gameplay::Frame& f,const CameraComponent& camera,unsigned tick) {
    if (f.shot[0]!=lastShot_) { lastShot_=f.shot[0]; hitTick_=tick; }
    for(const auto& e:f.placements) {
        auto& m=models_[e.id];
        if (m.asset!=e.model) {
            if (m.root) scene.Entity_Remove(m.root,true);
            m=load(scene,directory,e.model);
        }
        if (e.role==3 && !m.clips.empty()) {
            const char* next=e.enemy.mode==gameplay::Dead?"death":e.enemy.mode==gameplay::Chase?"move":
                e.enemy.mode==gameplay::Windup || e.enemy.mode==gameplay::Recovery?"attack":"idle";
            auto& anim=*scene.animations.GetComponent(m.clips.at(next));
            if (m.clip!=next) {
                if (!m.clip.empty()) scene.animations.GetComponent(m.clips.at(m.clip))->amount=0;
                m.clip=next;
                anim.amount=1;
                anim.last_update_time=-1;
            }
            const float length=std::max(.001f,anim.GetLength());
            // Windup and recovery are two phases of the same swing.
            const float elapsed=e.enemy.mode==gameplay::Recovery ? length :
                float(tick-std::min(tick,unsigned(e.enemy.since)))/60.f;
            const bool loop=e.enemy.mode==gameplay::Idle || e.enemy.mode==gameplay::Chase;
            anim.timer=anim.start+(loop?std::fmod(elapsed,length):std::min(length,elapsed));
        }
        const bool hit=lastShot_ && e.id==f.shot[2] && f.shot[3]>0 && tick-hitTick_<12;
        for(auto id:m.meshes) {
            auto* object=scene.objects.GetComponent(id);
            object->SetRenderable(e.visible);
            object->color=hit?XMFLOAT4{1,.22f,.17f,1}:XMFLOAT4{1,1,1,1};
        }
        auto* t=scene.transforms.GetComponent(m.root);
        XMStoreFloat4(&t->rotation_local,XMQuaternionRotationAxis(XMVectorSet(0,1,0,0),e.yaw));
        t->translation_local={e.origin[0], e.origin[1]-(e.role==3 && m.clips.empty()?m.bottom:0.f), e.origin[2]};
        t->SetDirty(); t->UpdateTransform();
    }
    if(held_!=f.weaponModel) {
        if(hand_.root) scene.Entity_Remove(hand_.root,true);
        hand_={}; held_=f.weaponModel;
        if(!held_.empty()) hand_=load(scene,directory,held_);
    }
    if(hand_.root) {
        auto forward=XMVector3Normalize(XMLoadFloat3(&camera.At));
        auto right=XMVector3Normalize(XMVector3Cross(XMVectorSet(0,1,0,0),forward));
        auto up=XMVector3Cross(forward,right);
        auto* t=scene.transforms.GetComponent(hand_.root);
        t->ClearTransform();
        t->Scale(XMFLOAT3{.45f,.45f,.45f});
        t->RotateRollPitchYaw(XMFLOAT3{-std::asin(std::clamp(camera.At.y,-1.f,1.f)),std::atan2(camera.At.x,camera.At.z),0});
        XMStoreFloat3(&t->translation_local,XMLoadFloat3(&camera.Eye)+forward*.57f+right*.13f-up*.12f);
        t->SetDirty(); t->UpdateTransform();
    }
}
XMFLOAT3 GameplayView::location(const Scene& scene,int id) const {
    return scene.transforms.GetComponent(models_.at(id).root)->GetPosition();
}
bool GameplayView::showsClip(const Scene& scene,int id,const std::string& clip,bool finished) const {
    const auto& m=models_.at(id);
    if (m.clip!=clip) return false;
    const auto* a=scene.animations.GetComponent(m.clips.at(clip));
    return a->amount>0 && (!finished || std::abs(a->last_update_time-a->end)<.002f);
}
bool GameplayView::showsEquipped(const Scene& scene) const {
    return !hand_.meshes.empty() && scene.objects.GetComponent(hand_.meshes.front())->IsRenderable();
}
bool GameplayView::showsHit(const Scene& scene,int id) const {
    auto it=models_.find(id);
    return it!=models_.end() && !it->second.meshes.empty() && scene.objects.GetComponent(it->second.meshes.front())->color.y<.3f;
}
bool GameplayView::shown(const Scene& scene,int id) const {
    auto it=models_.find(id);
    return it!=models_.end() && !it->second.meshes.empty() && scene.objects.GetComponent(it->second.meshes.front())->IsRenderable();
}

