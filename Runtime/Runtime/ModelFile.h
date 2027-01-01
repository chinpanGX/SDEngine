#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Asset/MetaFile.h"
#include "Asset/ModelData.h"
#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Core/Result.h"

namespace SDEngine
{
    // モデルのファイル 1 つと、その .meta を読んだ結果。
    struct ModelFileContent
    {
        Asset::ModelData model;
        // .vrm の MToon マテリアル（ModelData::materials と同じ並び）。.vrm 以外は空。
        std::vector<Asset::MToonMaterialDesc> mtoon_materials;
        Asset::MetaFileData meta;
    };

    // path は project_root からの相対（UTF-8）。.gltf、.glb、.vrm、.fbx を読む。
    // 失敗の理由は文で返す。ログには書かない。読めないときの扱いが、呼ぶ側で違うため。
    [[nodiscard]] Result<ModelFileContent, std::string> LoadModelFile(const std::filesystem::path& project_root,
                                                                      const std::string& path);
}
