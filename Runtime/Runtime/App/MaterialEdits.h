#pragma once

#include <string>

#include <nlohmann/json.hpp>

#include "Asset/AssetGuid.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"

namespace SDEngine::App
{
    // Material の編集（DocPatch / DocSet）。MaterialCache は描画ループの中で遅れて作るので、まだ無い間の
    // 編集は、順番を保ったまま溜めて、作った直後に流す。
    struct PendingMaterialEdit
    {
        Asset::AssetGuid guid;
        std::string path;
        nlohmann::json value;
        std::string yaml;
        bool is_set = false;
    };

    // 編集を、Lit の表と粒の表のどちらかに渡す。DocSet は、YAML のシェーダで決め、受けなかった方の表からその GUID を
    // 外す（外さないと、保存の前のファイルの種類で描かれる）。DocPatch は、その GUID が今どちらの種類かで決める。
    // どちらも読めないときは false で、何も変えない。
    bool ApplyMaterialEdit(RenderPipeline::MaterialCache& materials,
                           RenderPipeline::ParticleMaterialCache& particle_materials, const PendingMaterialEdit& edit);

    // 表がまだ無いときに、編集を溜めてよいか（Lit か粒のどちらかとして読めるか）。
    [[nodiscard]] bool IsValidMaterialEdit(const PendingMaterialEdit& edit);
}
