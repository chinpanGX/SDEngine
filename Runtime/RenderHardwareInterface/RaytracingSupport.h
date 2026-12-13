#pragma once

#include <cstdint>

struct ID3D12Device;

namespace SDEngine::RenderHardwareInterface
{
    class Device;

    // DXR の Tier（D3D12_RAYTRACING_TIER の値と同じ並び）。
    enum class RaytracingTier : uint32_t
    {
        NotSupported = 0,
        Tier1_0 = 10,
        Tier1_1 = 11,
        Tier1_2 = 12,
    };

    // 機能の問い合わせは、ここを通す。ID3D12Device::CheckFeatureSupport を直接呼ぶと、Debug Layer が
    // 「CheckFeatureSupport1 に移れ」の警告を出す。feature は D3D12_FEATURE の値（公開ヘッダに d3d12.h を出さないため
    // 整数で受ける）、data はその機能の D3D12_FEATURE_DATA_* の構造体。失敗したら false。
    [[nodiscard]] bool QueryFeatureSupport(ID3D12Device& device, uint32_t feature, void* data,
                                           uint32_t size_bytes) noexcept;

    // device の DXR の Tier を問い合わせる（D3D12_FEATURE_D3D12_OPTIONS5）。問い合わせに失敗したら NotSupported。
    [[nodiscard]] RaytracingTier QueryRaytracingTier(ID3D12Device& device) noexcept;
    [[nodiscard]] RaytracingTier GetRaytracingTier(Device& device) noexcept;
    // 「1.2」の形の文字列。NotSupported は「非対応」。
    [[nodiscard]] const char* ToString(RaytracingTier tier) noexcept;

    // RayQuery（DXR 1.1）を使う機能（BLAS と TLAS、RT のパス）を使えるか。
    [[nodiscard]] inline bool SupportsRayQuery(Device& device) noexcept
    {
        return GetRaytracingTier(device) >= RaytracingTier::Tier1_1;
    }

    // SER（Shader Execution Reordering、SM 6.9）の並べ替えをどのシェーダで使えるか。
    enum class ShaderExecutionReorderingSupport : uint32_t
    {
        None = 0,
        RayGenerationOnly = 1,
        Compute = 2,
    };

    // CheckFeatureSupport の結果を写したもの（公開ヘッダに d3d12.h を出さないため）。
    struct ShaderExecutionReorderingReport
    {
        // D3D_SHADER_MODEL の値（6.9 は 0x69）。
        uint32_t highest_shader_model = 0;
        // SER は DXR Tier 1.2 の必須の機能（Agility SDK のヘッダに SER の Tier の欄は無い）。
        RaytracingTier raytracing_tier = RaytracingTier::NotSupported;
        // SM 6.9 の DXC は ReorderThread をレイ生成シェーダでしか受け付けないので、問い合わせからは常に false。
        bool reorder_in_compute = false;
        // D3D12_OPTIONS22 の ShaderExecutionReorderingActuallyReorders（ログ用。false でも動くが並べ替えない）。
        bool actually_reorders = false;
    };

    [[nodiscard]] ShaderExecutionReorderingSupport DecideSerSupport(
        const ShaderExecutionReorderingReport& report) noexcept;
    [[nodiscard]] ShaderExecutionReorderingReport QueryShaderExecutionReordering(ID3D12Device& device) noexcept;
    [[nodiscard]] const char* ToString(ShaderExecutionReorderingSupport support) noexcept;
    [[nodiscard]] ShaderExecutionReorderingSupport SupportsShaderExecutionReordering(Device& device) noexcept;
}
