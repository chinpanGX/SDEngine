#pragma once

#include <array>
#include <cstdint>

#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/ResourceState.h"

namespace SDEngine::RenderGraph
{
    // グラフの中のリソースの番号。既定の値は、まだ何も指さない。
    struct TextureHandle
    {
        static constexpr uint32_t INVALID_INDEX = 0xFFFFFFFFu;

        uint32_t index = INVALID_INDEX;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return this->index != INVALID_INDEX;
        }
        [[nodiscard]] bool operator==(const TextureHandle&) const noexcept = default;
    };

    struct TextureDesc
    {
        uint32_t width = 0;
        uint32_t height = 0;
        RenderHardwareInterface::Format format = RenderHardwareInterface::Format::Rgba8Unorm;
        std::array<float, 4> clear_color = {0.0f, 0.0f, 0.0f, 1.0f};

        [[nodiscard]] bool operator==(const TextureDesc&) const noexcept = default;
    };

    // パスがリソースをどう使うか。バリアの計画（FR-RG-02）が、使い方から要る状態を決める。
    enum class Access : uint32_t
    {
        // シェーダから読む。Read の既定。
        ShaderRead,
        // Compute シェーダからも読む（ピクセルシェーダだけの ShaderRead では、Compute の読みがバリアの層に合わない）。
        ComputeShaderRead,
        // 描画先に書く。Write の既定。
        RenderTarget,
        DepthRead,
        DepthWrite,
        UnorderedAccess,
        CopySource,
        CopyDest,
    };

    // 使い方から、そのパスが動くときに要るリソースの状態を決める。
    [[nodiscard]] constexpr RenderHardwareInterface::ResourceState ToResourceState(Access access) noexcept
    {
        using State = RenderHardwareInterface::ResourceState;
        switch (access)
        {
        case Access::ShaderRead:
            return State::PixelShaderResource;
        case Access::ComputeShaderRead:
            return State::AllShaderResource;
        case Access::RenderTarget:
            return State::RenderTarget;
        case Access::DepthRead:
            return State::DepthRead;
        case Access::DepthWrite:
            return State::DepthWrite;
        case Access::UnorderedAccess:
            return State::UnorderedAccess;
        case Access::CopySource:
            return State::CopySource;
        case Access::CopyDest:
            return State::CopyDest;
        }
        return State::Common;
    }

    // パスが読む、または書くリソースと、その使い方。
    struct ResourceUse
    {
        TextureHandle handle;
        Access access = Access::ShaderRead;
    };

    // トランジェントのリソースを使う実行の一覧（CompiledGraph::GetExecutionList）の位置の範囲。first と last を含む。
    // 使わないリソースは first が NOT_USED（IsUsed() が false）。
    struct TransientLifetime
    {
        static constexpr uint32_t NOT_USED = 0xFFFFFFFFu;

        uint32_t first = NOT_USED;
        uint32_t last = 0;

        [[nodiscard]] bool IsUsed() const noexcept
        {
            return this->first != NOT_USED;
        }
        // 範囲が 1 つでも重なれば、同じメモリを使えない（使う順が前後に分かれていれば使える）。
        [[nodiscard]] bool Overlaps(const TransientLifetime& other) const noexcept
        {
            return this->first <= other.last && other.first <= this->last;
        }
        [[nodiscard]] bool operator==(const TransientLifetime&) const noexcept = default;
    };

    // initial_state は、SetImportedTexture で結ぶ実物の、Execute を始めるときの状態。final_state は、Execute の
    // 終わりに戻す状態。記述子だけなので、バリアの計画はデバイス無しで作れる。
    struct ImportedTextureDesc
    {
        uint32_t width = 0;
        uint32_t height = 0;
        RenderHardwareInterface::Format format = RenderHardwareInterface::Format::Rgba8Unorm;
        RenderHardwareInterface::ResourceState initial_state = RenderHardwareInterface::ResourceState::Common;
        RenderHardwareInterface::ResourceState final_state = RenderHardwareInterface::ResourceState::Common;
    };
}
