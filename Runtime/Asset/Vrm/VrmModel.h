#pragma once

#include <string>
#include <vector>

#include "Asset/ModelData.h"
#include "Asset/Vrm/HumanoidBone.h"
#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Asset/Vrm/VrmNodeConstraint.h"

namespace SDEngine::Asset
{
    // VRM 1.0 を読んだ CPU のデータ。GPU への転送は RenderPipeline が行う。
    struct VrmModel
    {
        // glTF の部分（メッシュ、ノードの木、テクスチャ）。座標は ImportGltf と同じく左手系。
        ModelData model;
        // model.materials と同じ並び（glTF の materials と同じ順）。
        std::vector<MToonMaterialDesc> materials;
        std::vector<HumanoidBone> humanoid_bones;
        // 使える制約だけ。先に計算するものから順に並ぶ。
        std::vector<VrmNodeConstraint> node_constraints;
        // VRMC_vrm.specVersion。
        std::string spec_version;
    };
}
