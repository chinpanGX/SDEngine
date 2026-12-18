#include "pch.h"

#include "RenderGraph/RenderGraphBuilder.h"

#include "Core/Assert.h"
#include "RenderGraph/RenderGraph.h"

namespace SDEngine::RenderGraph
{
    RenderGraphBuilder::RenderGraphBuilder(RenderGraph& graph_in, RenderPass& pass_in) noexcept
        : graph(graph_in), pass(pass_in)
    {
    }

    TextureHandle RenderGraphBuilder::Create(std::string_view name, const TextureDesc& desc)
    {
        Check(desc.width > 0 && desc.height > 0, "リソースの大きさが 0");
        const TextureHandle handle = this->graph.AddTransientResource(name, desc);
        this->pass.creates.push_back(handle);
        return handle;
    }

    void RenderGraphBuilder::Read(TextureHandle handle, Access access)
    {
        Check(this->graph.IsValidHandle(handle), "グラフに無いリソースを読もうとした");
        this->pass.reads.push_back({.handle = handle, .access = access});
    }

    void RenderGraphBuilder::Write(TextureHandle handle, Access access)
    {
        Check(this->graph.IsValidHandle(handle), "グラフに無いリソースに書こうとした");
        this->pass.writes.push_back({.handle = handle, .access = access});
        // 取り込んだリソースに書くパスは出力を持つので、カリングの根にする。
        if (this->graph.IsImported(handle))
        {
            this->pass.is_root = true;
        }
    }

    void RenderGraphBuilder::Read(BufferHandle handle, Access access)
    {
        this->pass.reads.push_back({.handle = this->ToCheckedResource(handle, access), .access = access});
    }

    void RenderGraphBuilder::Write(BufferHandle handle, Access access)
    {
        this->pass.writes.push_back({.handle = this->ToCheckedResource(handle, access), .access = access});
        // バッファと TLAS は、いつも取り込んだもの。書くパスは出力を持つので、カリングの根にする。
        this->pass.is_root = true;
    }

    TextureHandle RenderGraphBuilder::ToCheckedResource(BufferHandle handle, Access access) const
    {
        const TextureHandle resource{.index = handle.index};
        Check(this->graph.IsValidHandle(resource), "グラフに無いバッファか TLAS を宣言しようとした");
        const ResourceKind kind = this->graph.GetResource(resource).kind;
        Check(kind != ResourceKind::Texture, "テクスチャを、バッファのハンドルで宣言しようとした");
        // 使い方が種類と合わないと、バリアの計画が、TLAS に状態の遷移を、バッファに TLAS の UAV のバリアを出す。
        Check((kind == ResourceKind::AccelerationStructure) == IsAccelerationStructureAccess(access),
              "TLAS には AccelerationStructureRead か AccelerationStructureWrite を、バッファにはそのほかを渡す");
        return resource;
    }

    void RenderGraphBuilder::SetQueue(QueueType queue) noexcept
    {
        this->pass.queue = queue;
    }

    void RenderGraphBuilder::AllowPassCulling(bool allow) noexcept
    {
        this->pass.allow_culling = allow;
        if (!allow)
        {
            this->pass.is_root = true;
        }
    }
}
