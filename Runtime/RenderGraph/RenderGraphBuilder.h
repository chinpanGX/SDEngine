#pragma once

#include <string_view>

#include "RenderGraph/QueueType.h"
#include "RenderGraph/RenderGraphResources.h"

namespace SDEngine::RenderGraph
{
    class RenderGraph;
    struct RenderPass;

    // setup に渡す。パスが作る、読む、書くリソースを宣言する。
    class RenderGraphBuilder
    {
      public:
        RenderGraphBuilder(RenderGraph& graph_in, RenderPass& pass_in) noexcept;

        // 名前は、使い回すリソースの枠の std::string に assign する（パスの名前と同じ理由）。
        [[nodiscard]] TextureHandle Create(std::string_view name, const TextureDesc& desc);
        // access は使い方。バリアの状態を決める。既定は、Read がシェーダから読む、Write
        // が描画先。深度、UAV、コピーは明示する。
        void Read(TextureHandle handle, Access access = Access::ShaderRead);
        void Write(TextureHandle handle, Access access = Access::RenderTarget);
        // 取り込んだバッファと TLAS。既定の使い方は無い（バッファと TLAS で使い方が違うため）。TLAS には
        // AccelerationStructureRead と AccelerationStructureWrite だけを、バッファにはそのほかを渡す。
        void Read(BufferHandle handle, Access access);
        void Write(BufferHandle handle, Access access);
        // false にすると、出力を持たないパス（読み戻しなど）をカリングしない。
        void AllowPassCulling(bool allow) noexcept;
        // パスを実行するキュー（既定は Graphics）。Compute のパスは、RenderGraph::SetAsyncComputeEnabled(false)
        // のときは Graphics で実行する。
        void SetQueue(QueueType queue) noexcept;

      private:
        // リソースの表の番号に直す。種類と使い方が合わない宣言は、Check で止める。
        [[nodiscard]] TextureHandle ToCheckedResource(BufferHandle handle, Access access) const;

        RenderGraph& graph;
        RenderPass& pass;
    };
}
