#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/MaterialLoader.h"
#include "Asset/ParticleMaterialDesc.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // URP の Particles/Unlit のシェーダの参照か（Material の m_Shader の確認）。GUID と fileID の両方を見る。
    [[nodiscard]] bool IsParticlesUnlitShader(const AssetGuid& guid, int64_t file_id) noexcept;

    // 同じく、Particles/Lit のシェーダの参照か。
    [[nodiscard]] bool IsParticlesLitShader(const AssetGuid& guid, int64_t file_id) noexcept;

    // Particles/Unlit か Particles/Lit の .mat の YAML を読む。m_Shader がどちらでもないとき、YAML として読めないときは
    // MaterialFileError。_Blend は、いちばん近い整数（ちょうど中間は偶数）にして 0〜3 に収める。無いときと数でない
    // ときは Alpha。_Surface は見ない（Unity で作った不透明の .mat も、_Blend の重ね方で描く）。
    [[nodiscard]] Result<ParticleMaterialDesc, MaterialFileError> LoadParticleMaterial(std::string_view yaml);

    [[nodiscard]] Result<ParticleMaterialDesc, MaterialFileError> LoadParticleMaterialFile(
        const std::filesystem::path& path);

    // 経路と値の形は ApplyMaterialPatch と同じ。知らない経路、形の違う値は false で、desc を変えない。
    // _Metallic、_Smoothness、_BumpScale、_BumpMap は、Particles/Lit でなければ知らない経路として扱う。
    [[nodiscard]] bool ApplyParticleMaterialPatch(ParticleMaterialDesc& desc, std::string_view path,
                                                  const nlohmann::json& value);
}
