#pragma once

#include "wiScene.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace quake_import {

// Sample an authored key through Wicked's native animation system after deserialization.
// The caller passes a temporary scene, so this cannot change the saved or edited scene.
inline size_t sampleMorphClips(wi::scene::Scene& scene) {
    using Animation = wi::scene::AnimationComponent;
    for (size_t i = 0; i < scene.animations.GetCount(); ++i)
        scene.animations[i].Stop();
    size_t sampled = 0;
    for (size_t i = 0; i < scene.animations.GetCount(); ++i) {
        auto& clip = scene.animations[i];
        for (const auto& channel : clip.channels) {
            if (channel.path != Animation::AnimationChannel::Path::WEIGHTS) continue;
            auto* mesh = scene.meshes.GetComponent(channel.target);
            if (!mesh) {
                if (auto* object = scene.objects.GetComponent(channel.target))
                    mesh = scene.meshes.GetComponent(object->meshID);
            }
            if (!mesh || mesh->morph_targets.empty() || channel.samplerIndex < 0 ||
                size_t(channel.samplerIndex) >= clip.samplers.size())
                throw std::runtime_error("Missing native morph target or sampler");
            auto& sampler = clip.samplers[channel.samplerIndex];
            const auto* data = scene.animation_datas.GetComponent(sampler.data);
            const size_t count = mesh->morph_targets.size();
            if (sampler.mode != Animation::AnimationSampler::STEP || !data || data->keyframe_times.empty() ||
                data->keyframe_data.size() != data->keyframe_times.size() * count)
                throw std::runtime_error("Invalid native alias-model keyframes");

            const size_t key = data->keyframe_times.size() > 2 ? 1 : 0;
            for (auto& target : mesh->morph_targets) target.weight = -2.0f;
            clip.timer = data->keyframe_times[key];
            clip.Play();
            wi::jobsystem::context jobs;
            scene.ScanAnimationDependencies();
            scene.RunAnimationUpdateSystem(jobs);
            wi::jobsystem::Wait(jobs);
            clip.Stop();
            for (size_t j = 0; j < count; ++j) {
                if (std::abs(mesh->morph_targets[j].weight - data->keyframe_data[key * count + j]) > 0.0001f)
                    throw std::runtime_error("Native animation failed to apply the imported morph weights");
            }
            ++sampled;
            break;
        }
    }
    return sampled;
}

inline void verifyScene(const wi::scene::Scene& imported, wi::scene::Scene& reopened) {
    if (reopened.meshes.GetCount() != imported.meshes.GetCount() ||
        reopened.animations.GetCount() != imported.animations.GetCount())
        throw std::runtime_error("Incomplete imported scene");
    size_t morphs = 0, textures = 0;
    for (size_t i = 0; i < reopened.meshes.GetCount(); ++i)
        morphs += reopened.meshes[i].morph_targets.size();
    for (size_t i = 0; i < reopened.materials.GetCount(); ++i) {
        const auto& material = reopened.materials[i];
        for (const auto& slot : material.textures) {
            if (!slot.name.empty() && (!slot.resource.IsValid() || !slot.resource.GetTexture().IsValid()))
                throw std::runtime_error("Missing imported texture: " + slot.name);
        }
        if (material.textures[wi::scene::MaterialComponent::BASECOLORMAP].resource.IsValid()) ++textures;
    }
    size_t entities = 0;
    for (size_t i = 0; i < reopened.metadatas.GetCount(); ++i)
        if (reopened.metadatas[i].string_values.has("quake.classname")) ++entities;
    const size_t sampled = sampleMorphClips(reopened);
    std::printf("Imported meshes=%zu animations=%zu morphTargets=%zu texturedMaterials=%zu sampledClips=%zu mapEntities=%zu\n",
        reopened.meshes.GetCount(), reopened.animations.GetCount(), morphs, textures, sampled, entities);
    std::fflush(stdout);
}
}
