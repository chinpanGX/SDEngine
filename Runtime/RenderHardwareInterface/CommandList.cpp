#include "pch.h"

#include "RenderHardwareInterface/CommandList.h"

#include <ranges>

#include "Core/Assert.h"
#include "RenderHardwareInterface/AccelerationStructure.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Internal.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RaytracingPipeline.h"
#include "RenderHardwareInterface/Texture.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        void RecordCopyToTexture(ID3D12GraphicsCommandList& list, ID3D12Resource& source, uint64_t source_offset,
                                 Texture& texture, uint32_t subresource, const SubresourceFootprint& footprint,
                                 uint32_t x, uint32_t y)
        {
            Check(source_offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0,
                  "アップロードの場所の offset が 512 バイトの境目でない");
            Check(subresource < texture.GetMipLevels(), "サブリソースの番号がテクスチャの外");

            D3D12_TEXTURE_COPY_LOCATION destination = {};
            destination.pResource = texture.GetResource();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = subresource;

            D3D12_TEXTURE_COPY_LOCATION from = {};
            from.pResource = &source;
            from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint.Offset = source_offset + footprint.offset;
            from.PlacedFootprint.Footprint.Format = Detail::ToDxgiFormat(texture.GetFormat());
            from.PlacedFootprint.Footprint.Width = footprint.width;
            from.PlacedFootprint.Footprint.Height = footprint.height;
            from.PlacedFootprint.Footprint.Depth = 1;
            from.PlacedFootprint.Footprint.RowPitch = footprint.row_pitch;
            list.CopyTextureRegion(&destination, x, y, 0, &from, nullptr);
        }
    }

    CommandList::~CommandList() = default;

    Result<std::unique_ptr<CommandList>> CommandList::Create(Device& device, QueueKind kind)
    {
        std::unique_ptr<CommandList> commands(new CommandList());
        ID3D12Device* d3d12_device = device.GetD3D12Device();
        HRESULT hr = d3d12_device->CreateCommandAllocator(kind == QueueKind::Compute ? D3D12_COMMAND_LIST_TYPE_COMPUTE
                                                                                     : D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                          IID_PPV_ARGS(&commands->allocator));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        hr = d3d12_device->CreateCommandList(
            0, kind == QueueKind::Compute ? D3D12_COMMAND_LIST_TYPE_COMPUTE : D3D12_COMMAND_LIST_TYPE_DIRECT,
            commands->allocator.Get(), nullptr, IID_PPV_ARGS(&commands->list));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        // Enhanced Barriers 用。取れなくても従来のバリアで動く（SetBarrierMode が止める）。
        commands->list.As(&commands->list7);
        commands->list.As(&commands->list4);
        // 作った直後は記録中なので、閉じて Begin から使う形にそろえる。
        hr = commands->list->Close();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        // 先頭のリストと、キューの切り替えのたびに Restart で足す 1 本ずつ。
        commands->natives.reserve(1 + ESTIMATED_QUEUE_SWITCHES_PER_FRAME);
        commands->natives.push_back({commands->list, commands->list7, commands->list4});
        return commands;
    }

    void CommandList::UseNative(uint32_t index)
    {
        const NativeList& native = this->natives[index];
        this->native_index = index;
        this->list = native.list;
        this->list7 = native.list7;
        this->list4 = native.list4;
    }

    Result<void> CommandList::Begin()
    {
        this->emitted_barriers = 0;
        this->draw_count = 0;
        this->bound_heap = nullptr;
        this->UseNative(0);
        HRESULT hr = this->allocator->Reset();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        hr = this->list->Reset(this->allocator.Get(), nullptr);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }

    Result<void> CommandList::Begin(ID3D12CommandAllocator& external_allocator)
    {
        this->emitted_barriers = 0;
        this->draw_count = 0;
        this->bound_heap = nullptr;
        this->UseNative(0);
        const HRESULT hr = this->list->Reset(&external_allocator, nullptr);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }

    Result<void> CommandList::Restart(ID3D12CommandAllocator& reused_allocator)
    {
        if (this->native_index + 1 < this->natives.size())
        {
            this->UseNative(this->native_index + 1);
            if (const HRESULT hr = this->list->Reset(&reused_allocator, nullptr); FAILED(hr))
            {
                return std::unexpected(hr);
            }
        }
        else
        {
            // 足りないときだけ作る（作った直後は記録中）。フレームの区切りの数が落ち着けば、もう作らない。
            Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
            NativeList native;
            HRESULT hr = this->list->GetDevice(IID_PPV_ARGS(&d3d12_device));
            if (SUCCEEDED(hr))
            {
                hr = d3d12_device->CreateCommandList(0, this->list->GetType(), &reused_allocator, nullptr,
                                                     IID_PPV_ARGS(&native.list));
            }
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            native.list.As(&native.list7);
            native.list.As(&native.list4);
            this->natives.push_back(std::move(native));
            this->UseNative(static_cast<uint32_t>(this->natives.size() - 1));
        }
        // 新しいリストには記述子ヒープの結びが無い。フレームの初めに 1 回だけ結ぶ呼び出し側のために結び直す。
        if (this->bound_heap != nullptr)
        {
            this->SetDescriptorHeaps(*this->bound_heap);
        }
        return {};
    }

    Result<void> CommandList::End()
    {
        const HRESULT hr = this->list->Close();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }

    namespace
    {
        // 1 回の ResourceBarriers で出せる数の上限（パスが触るリソースの数。固定の置き場に詰め、確保しない）。
        constexpr size_t MAX_BARRIERS = 32;
        constexpr uint32_t ALL_SUBRESOURCES = 0xFFFFFFFFu;

        // before の Sync と Access は今の状態（D3D12 の値）から、Layout は texture が持つ値から作る。
        D3D12_TEXTURE_BARRIER MakeTextureBarrier(Texture& texture, const EnhancedBarrierDesc& before,
                                                 const EnhancedBarrierDesc& after)
        {
            D3D12_TEXTURE_BARRIER barrier = {};
            barrier.SyncBefore = static_cast<D3D12_BARRIER_SYNC>(before.sync);
            barrier.SyncAfter = static_cast<D3D12_BARRIER_SYNC>(after.sync);
            barrier.AccessBefore = static_cast<D3D12_BARRIER_ACCESS>(before.access);
            barrier.AccessAfter = static_cast<D3D12_BARRIER_ACCESS>(after.access);
            barrier.LayoutBefore = static_cast<D3D12_BARRIER_LAYOUT>(texture.GetLayout());
            barrier.LayoutAfter = static_cast<D3D12_BARRIER_LAYOUT>(after.layout);
            barrier.pResource = texture.GetResource();
            // NumMipLevels が 0 のときは IndexOrFirstMipLevel がサブリソースの番号で、0xFFFFFFFF は全サブリソース。
            barrier.Subresources.IndexOrFirstMipLevel = ALL_SUBRESOURCES;
            barrier.Subresources.NumMipLevels = 0;
            barrier.Flags = D3D12_TEXTURE_BARRIER_FLAG_NONE;
            return barrier;
        }

        // Sync、Access、Layout がすべて同じなら、バリアは要らない。
        bool NeedsEnhancedBarrier(const Texture& texture, const EnhancedBarrierDesc& before,
                                  const EnhancedBarrierDesc& after)
        {
            return before.sync != after.sync || before.access != after.access || texture.GetLayout() != after.layout;
        }

        void SubmitTextureBarriers(ID3D12GraphicsCommandList7& list, const D3D12_TEXTURE_BARRIER* barriers,
                                   uint32_t count, uint32_t& emitted)
        {
            emitted += count;
            D3D12_BARRIER_GROUP group = {};
            group.Type = D3D12_BARRIER_TYPE_TEXTURE;
            group.NumBarriers = count;
            group.pTextureBarriers = barriers;
            list.Barrier(1, &group);
        }

        // 従来の API で作ったままのテクスチャ（Layout が LAYOUT_LEGACY）を、従来のバリアで COMMON へ遷移させ、Enhanced
        // のバリアを使える形にする。最初の 1 回だけ出る。
        void LeaveLegacyState(ID3D12GraphicsCommandList& list, Texture& texture, uint32_t& emitted)
        {
            if (texture.GetLayout() != LAYOUT_LEGACY)
            {
                return;
            }
            constexpr uint32_t COMMON_STATE = 0;
            if (texture.GetState() != COMMON_STATE)
            {
                D3D12_RESOURCE_BARRIER barrier = {};
                barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition.pResource = texture.GetResource();
                barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(texture.GetState());
                barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
                list.ResourceBarrier(1, &barrier);
                ++emitted;
            }
            texture.SetState(COMMON_STATE);
            texture.SetLayout(static_cast<uint32_t>(D3D12_BARRIER_LAYOUT_COMMON));
        }

        // 今の状態から after の組へ。出した（または状態だけ更新した）ら、texture の状態と Layout を更新する。
        void TransitionEnhanced(ID3D12GraphicsCommandList& legacy_list, ID3D12GraphicsCommandList7& list,
                                Texture& texture, uint32_t state, const EnhancedBarrierDesc& after, uint32_t& emitted)
        {
            LeaveLegacyState(legacy_list, texture, emitted);
            const EnhancedBarrierDesc before = ToEnhancedBarrierFromD3D12State(texture.GetState());
            Check(before.is_valid && after.is_valid, "Enhanced Barriers の表に無いリソースの状態");
            if (NeedsEnhancedBarrier(texture, before, after))
            {
                const D3D12_TEXTURE_BARRIER barrier = MakeTextureBarrier(texture, before, after);
                SubmitTextureBarriers(list, &barrier, 1, emitted);
            }
            texture.SetState(state);
            texture.SetLayout(after.layout);
        }

        // メモリの持ち主の切り替え。after の中身は未定義（Layout を UNDEFINED から始め、DISCARD を付ける）。
        void AliasingEnhanced(ID3D12GraphicsCommandList& legacy_list, ID3D12GraphicsCommandList7& list, Texture& after,
                              uint32_t& emitted)
        {
            // 従来の状態（RENDER_TARGET など）のまま Enhanced のバリアを出すと、Debug Layer が相互運用の違反とする。
            // 先に COMMON へ戻し、バリアのあとで元の状態に合う Layout にする。
            const uint32_t state = after.GetState();
            const EnhancedBarrierDesc target = ToEnhancedBarrierFromD3D12State(state);
            LeaveLegacyState(legacy_list, after, emitted);
            after.SetState(state);
            Check(target.is_valid, "Enhanced Barriers の表に無いリソースの状態");
            D3D12_TEXTURE_BARRIER barrier = {};
            barrier.SyncBefore = D3D12_BARRIER_SYNC_ALL;
            barrier.SyncAfter = static_cast<D3D12_BARRIER_SYNC>(target.sync);
            barrier.AccessBefore = D3D12_BARRIER_ACCESS_NO_ACCESS;
            barrier.AccessAfter = static_cast<D3D12_BARRIER_ACCESS>(target.access);
            barrier.LayoutBefore = D3D12_BARRIER_LAYOUT_UNDEFINED;
            barrier.LayoutAfter = static_cast<D3D12_BARRIER_LAYOUT>(target.layout);
            barrier.pResource = after.GetResource();
            barrier.Subresources.IndexOrFirstMipLevel = ALL_SUBRESOURCES;
            barrier.Subresources.NumMipLevels = 0;
            barrier.Flags = D3D12_TEXTURE_BARRIER_FLAG_DISCARD;
            SubmitTextureBarriers(list, &barrier, 1, emitted);
            after.SetLayout(target.layout);
        }
    }

    void CommandList::SetBarrierMode(BarrierMode mode)
    {
        Check(mode == BarrierMode::Legacy || this->list7 != nullptr,
              "Enhanced Barriers を使えない CommandList で Enhanced を選んだ");
        this->barrier_mode = mode;
    }

    BarrierMode CommandList::GetBarrierMode() const noexcept
    {
        return this->barrier_mode;
    }

    uint32_t CommandList::GetEmittedBarrierCount() const noexcept
    {
        return this->emitted_barriers;
    }

    void CommandList::PrepareForEnhancedBarriers(Texture& texture)
    {
        if (this->barrier_mode == BarrierMode::Enhanced)
        {
            // COMMON を経由して、今の状態のまま Enhanced のバリアを使える形にする（状態は変わらない）。
            const uint32_t state = texture.GetState();
            if (texture.GetLayout() == LAYOUT_LEGACY && state != 0)
            {
                const EnhancedBarrierDesc current = ToEnhancedBarrierFromD3D12State(state);
                Check(current.is_valid, "Enhanced Barriers の表に無いリソースの状態");
                LeaveLegacyState(*this->list.Get(), texture, this->emitted_barriers);
                TransitionEnhanced(*this->list.Get(), *this->list7.Get(), texture, state, current,
                                   this->emitted_barriers);
            }
            else
            {
                LeaveLegacyState(*this->list.Get(), texture, this->emitted_barriers);
            }
        }
    }

    void CommandList::Transition(Texture& texture, uint32_t state)
    {
        if (texture.GetState() == state)
        {
            return;
        }
        if (this->barrier_mode == BarrierMode::Enhanced)
        {
            TransitionEnhanced(*this->list.Get(), *this->list7.Get(), texture, state,
                               ToEnhancedBarrierFromD3D12State(state), this->emitted_barriers);
            return;
        }
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture.GetResource();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(texture.GetState());
        barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(state);
        this->list->ResourceBarrier(1, &barrier);
        ++this->emitted_barriers;
        texture.SetState(state);
        texture.SetLayout(LAYOUT_LEGACY);
    }

    void CommandList::ResourceBarriers(std::span<const ResourceTransition> transitions)
    {
        if (this->barrier_mode == BarrierMode::Enhanced)
        {
            // D3D12_TEXTURE_BARRIER の並びは固定の置き場に詰め、毎フレームの確保を避ける。
            std::array<D3D12_TEXTURE_BARRIER, MAX_BARRIERS> barriers = {};
            std::array<Texture*, MAX_BARRIERS> textures = {};
            std::array<uint32_t, MAX_BARRIERS> states = {};
            std::array<uint32_t, MAX_BARRIERS> layouts = {};
            uint32_t barrier_count = 0;
            uint32_t update_count = 0;
            for (const ResourceTransition& transition : transitions)
            {
                Check(transition.texture != nullptr, "遷移させるテクスチャが空");
                const uint32_t after_state = ToD3D12State(transition.after);
                if (transition.texture->GetState() == after_state)
                {
                    continue;
                }
                LeaveLegacyState(*this->list.Get(), *transition.texture, this->emitted_barriers);
                Check(update_count < MAX_BARRIERS, "1 回に出すバリアの数が上限を超えた");
                const EnhancedBarrierDesc before = ToEnhancedBarrierFromD3D12State(transition.texture->GetState());
                const EnhancedBarrierDesc after = ToEnhancedBarrier(transition.after);
                Check(before.is_valid && after.is_valid, "Enhanced Barriers の表に無いリソースの状態");
                if (NeedsEnhancedBarrier(*transition.texture, before, after))
                {
                    barriers[barrier_count] = MakeTextureBarrier(*transition.texture, before, after);
                    ++barrier_count;
                }
                textures[update_count] = transition.texture;
                states[update_count] = after_state;
                layouts[update_count] = after.layout;
                ++update_count;
            }
            if (barrier_count > 0)
            {
                SubmitTextureBarriers(*this->list7.Get(), barriers.data(), barrier_count, this->emitted_barriers);
            }
            for (uint32_t index = 0; index < update_count; ++index)
            {
                textures[index]->SetState(states[index]);
                textures[index]->SetLayout(layouts[index]);
            }
            return;
        }

        // 1 回の呼び出しの数は少ない（パスが触るリソースの数）ので、固定の長さの置き場に詰める。
        std::array<D3D12_RESOURCE_BARRIER, MAX_BARRIERS> barriers = {};
        std::array<Texture*, MAX_BARRIERS> textures = {};
        std::array<uint32_t, MAX_BARRIERS> states = {};
        uint32_t count = 0;
        for (const ResourceTransition& transition : transitions)
        {
            Check(transition.texture != nullptr, "遷移させるテクスチャが空");
            const uint32_t after = ToD3D12State(transition.after);
            if (transition.texture->GetState() == after)
            {
                continue;
            }
            Check(count < MAX_BARRIERS, "1 回に出すバリアの数が上限を超えた");
            D3D12_RESOURCE_BARRIER& barrier = barriers[count];
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = transition.texture->GetResource();
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(transition.texture->GetState());
            barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(after);
            textures[count] = transition.texture;
            states[count] = after;
            ++count;
        }
        if (count == 0)
        {
            return;
        }
        this->list->ResourceBarrier(count, barriers.data());
        this->emitted_barriers += count;
        for (uint32_t index = 0; index < count; ++index)
        {
            textures[index]->SetState(states[index]);
            textures[index]->SetLayout(LAYOUT_LEGACY);
        }
    }

    void CommandList::AliasingBarrier(Texture& before, Texture& after)
    {
        if (this->barrier_mode == BarrierMode::Enhanced)
        {
            AliasingEnhanced(*this->list.Get(), *this->list7.Get(), after, this->emitted_barriers);
            return;
        }
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
        barrier.Aliasing.pResourceBefore = before.GetResource();
        barrier.Aliasing.pResourceAfter = after.GetResource();
        this->list->ResourceBarrier(1, &barrier);
        ++this->emitted_barriers;
    }

    void CommandList::AliasingBarrierFromAll(Texture& after)
    {
        if (this->barrier_mode == BarrierMode::Enhanced)
        {
            AliasingEnhanced(*this->list.Get(), *this->list7.Get(), after, this->emitted_barriers);
            return;
        }
        // pResourceBefore が nullptr は、重なるすべてのリソースを指す（D3D12 の決まり）。
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
        barrier.Aliasing.pResourceAfter = after.GetResource();
        this->list->ResourceBarrier(1, &barrier);
        ++this->emitted_barriers;
    }

    void CommandList::DiscardResource(Texture& texture)
    {
        this->list->DiscardResource(texture.GetResource(), nullptr);
    }

    void CommandList::TransitionToShaderResource(Texture& texture)
    {
        this->Transition(texture,
                         D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }

    void CommandList::TransitionToUnorderedAccess(Texture& texture)
    {
        this->Transition(texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }

    void CommandList::ClearRenderTarget(Texture& texture, const std::array<float, 4>& color)
    {
        this->Transition(texture, D3D12_RESOURCE_STATE_RENDER_TARGET);
        this->list->ClearRenderTargetView(texture.GetRtv(), color.data(), 0, nullptr);
    }

    void CommandList::SetDescriptorHeaps(const DescriptorHeap& heap)
    {
        const std::array<ID3D12DescriptorHeap*, 2> heaps = {heap.GetResourceHeap(), heap.GetSamplerHeap()};
        this->list->SetDescriptorHeaps(static_cast<UINT>(heaps.size()), heaps.data());
        this->bound_heap = &heap;
    }

    const DescriptorHeap* CommandList::GetBoundDescriptorHeap() const noexcept
    {
        return this->bound_heap;
    }

    void CommandList::SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& target)
    {
        this->Transition(target, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const auto rtv = target.GetRtv();
        this->list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        this->list->SetGraphicsRootSignature(root.Get());
        this->list->SetPipelineState(pipeline.Get());
        this->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void CommandList::SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& target,
                                  Texture& depth)
    {
        this->Transition(target, D3D12_RESOURCE_STATE_RENDER_TARGET);
        this->Transition(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        const auto rtv = target.GetRtv();
        const auto dsv = depth.GetDsv();
        this->list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        this->list->SetGraphicsRootSignature(root.Get());
        this->list->SetPipelineState(pipeline.Get());
        this->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void CommandList::SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline,
                                  std::span<Texture* const> targets, Texture& depth)
    {
        Check(!targets.empty() && targets.size() <= D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT,
              "描画先の数が 1 から 8 の外");
        std::array<D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT> rtvs = {};
        for (const auto& [index, target] : std::views::enumerate(targets))
        {
            Check(target != nullptr, "描画先のテクスチャが空");
            this->Transition(*target, D3D12_RESOURCE_STATE_RENDER_TARGET);
            rtvs[index] = target->GetRtv();
        }
        this->Transition(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        const auto dsv = depth.GetDsv();
        this->list->OMSetRenderTargets(static_cast<UINT>(targets.size()), rtvs.data(), FALSE, &dsv);
        this->list->SetGraphicsRootSignature(root.Get());
        this->list->SetPipelineState(pipeline.Get());
        this->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void CommandList::SetPipelineDepthOnly(const RootSignature& root, const GraphicsPipelineState& pipeline,
                                           Texture& depth)
    {
        this->Transition(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        const auto dsv = depth.GetDsv();
        this->list->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
        this->list->SetGraphicsRootSignature(root.Get());
        this->list->SetPipelineState(pipeline.Get());
        this->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void CommandList::SetStencilReference(uint32_t reference)
    {
        this->list->OMSetStencilRef(reference);
    }

    void CommandList::ClearDepthStencil(Texture& depth)
    {
        this->Transition(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        this->list->ClearDepthStencilView(depth.GetDsv(), D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 0.0f, 0, 0,
                                          nullptr);
    }

    void CommandList::ClearShadowMap(Texture& shadow_map, uint32_t slice)
    {
        this->Transition(shadow_map, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        this->list->ClearDepthStencilView(shadow_map.GetDsv(slice), D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
    }

    void CommandList::SetPipelineDepthOnly(const RootSignature& root, const GraphicsPipelineState& pipeline,
                                           Texture& shadow_map, uint32_t slice)
    {
        this->Transition(shadow_map, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        const auto dsv = shadow_map.GetDsv(slice);
        this->list->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
        this->list->SetGraphicsRootSignature(root.Get());
        this->list->SetPipelineState(pipeline.Get());
        this->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void CommandList::SetViewportAndScissorRect(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
    {
        const D3D12_VIEWPORT viewport{
            static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height), 0, 1};
        const D3D12_RECT scissor{static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x + width),
                                 static_cast<LONG>(y + height)};
        this->list->RSSetViewports(1, &viewport);
        this->list->RSSetScissorRects(1, &scissor);
    }

    void CommandList::SetRootConstants(std::span<const float> values)
    {
        Check(values.size() == RootSignature::CONSTANT_COUNT, "ルート定数の数がルートシグネチャと違う");
        this->list->SetGraphicsRoot32BitConstants(0, static_cast<UINT>(values.size()), values.data(), 0);
    }

    void CommandList::SetRootConstants(std::span<const uint32_t> values)
    {
        Check(values.size() == RootSignature::CONSTANT_COUNT, "ルート定数の数がルートシグネチャと違う");
        this->list->SetGraphicsRoot32BitConstants(0, static_cast<UINT>(values.size()), values.data(), 0);
    }

    void CommandList::SetViewportAndScissor(uint32_t width, uint32_t height)
    {
        const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        this->list->RSSetViewports(1, &viewport);
        this->list->RSSetScissorRects(1, &scissor);
    }

    void CommandList::SetScissor(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom)
    {
        const D3D12_RECT scissor{static_cast<LONG>(left), static_cast<LONG>(top), static_cast<LONG>(right),
                                 static_cast<LONG>(bottom)};
        this->list->RSSetScissorRects(1, &scissor);
    }

    void CommandList::Draw(uint32_t vertex_count)
    {
        ++this->draw_count;
        this->list->DrawInstanced(vertex_count, 1, 0, 0);
    }

    uint32_t CommandList::GetDrawCount() const noexcept
    {
        return this->draw_count;
    }

    void CommandList::SetComputePipeline(const RootSignature& root, const ComputePipelineState& pipeline)
    {
        this->list->SetComputeRootSignature(root.Get());
        this->list->SetPipelineState(pipeline.Get());
    }

    void CommandList::SetComputeRootConstants(std::span<const uint32_t> values)
    {
        Check(values.size() == RootSignature::CONSTANT_COUNT, "ルート定数の数がルートシグネチャと違う");
        this->list->SetComputeRoot32BitConstants(0, static_cast<UINT>(values.size()), values.data(), 0);
    }

    void CommandList::Dispatch(uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z)
    {
        this->list->Dispatch(group_count_x, group_count_y, group_count_z);
    }

    void CommandList::SetRaytracingPipeline(const RootSignature& root, const RaytracingPipeline& pipeline)
    {
        Check(this->list4 != nullptr, "ID3D12GraphicsCommandList4 が無い");
        this->list4->SetComputeRootSignature(root.Get());
        this->list4->SetPipelineState1(pipeline.Get());
    }

    void CommandList::DispatchRays(const RaytracingPipeline& pipeline, uint32_t width)
    {
        Check(this->list4 != nullptr, "ID3D12GraphicsCommandList4 が無い");
        constexpr uint64_t stride = RaytracingPipeline::RECORD_STRIDE;
        const uint64_t table = pipeline.GetShaderTableAddress();
        D3D12_DISPATCH_RAYS_DESC desc = {};
        desc.RayGenerationShaderRecord = {table, stride};
        desc.MissShaderTable = {table + stride, stride, stride};
        desc.HitGroupTable = {table + 2 * stride, stride, stride};
        desc.Width = width;
        desc.Height = 1;
        desc.Depth = 1;
        this->list4->DispatchRays(&desc);
    }

    void CommandList::TransitionBuffer(Buffer& buffer, ResourceState before, ResourceState after)
    {
        if (before == after)
        {
            return;
        }
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = buffer.GetResource();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(ToD3D12State(before));
        barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(ToD3D12State(after));
        this->list->ResourceBarrier(1, &barrier);
    }

    void CommandList::UavBarrier(Buffer& buffer)
    {
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = buffer.GetResource();
        this->list->ResourceBarrier(1, &barrier);
    }

    void CommandList::BuildBottomLevelAS(BottomLevelAS& blas)
    {
        Check(this->list4 != nullptr, "ID3D12GraphicsCommandList4 が無い");
        blas.RecordBuild(*this->list4.Get());
        this->UavBarrier(blas.GetResultBuffer());
    }

    void CommandList::UpdateBottomLevelAS(BottomLevelAS& blas)
    {
        Check(this->list4 != nullptr, "ID3D12GraphicsCommandList4 が無い");
        blas.RecordUpdate(*this->list4.Get());
        this->UavBarrier(blas.GetResultBuffer());
    }

    void CommandList::BuildTopLevelAS(TopLevelAS& tlas, uint32_t slot)
    {
        Check(this->list4 != nullptr, "ID3D12GraphicsCommandList4 が無い");
        tlas.RecordBuild(*this->list4.Get(), slot);
        this->UavBarrier(tlas.GetResultBuffer());
    }

    void CommandList::CopyBufferToReadback(Buffer& buffer, const ReadbackBuffer& readback)
    {
        Check(buffer.GetDesc().allow_unordered_access, "UAV にできないバッファを読み戻した");
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = buffer.GetResource();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        this->list->ResourceBarrier(1, &barrier);
        this->CopyBufferToReadbackFromCopySource(buffer, readback);
        // 次の使い方のために UAV へ戻す。
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        this->list->ResourceBarrier(1, &barrier);
    }

    void CommandList::CopyBufferToReadbackFromCopySource(Buffer& buffer, const ReadbackBuffer& readback)
    {
        Check(readback.GetBufferSize() > 0 && readback.GetBufferSize() <= buffer.GetSize(),
              "読み戻しのバッファがバッファより大きい");
        this->list->CopyBufferRegion(readback.GetResource(), 0, buffer.GetResource(), 0, readback.GetBufferSize());
    }

    void CommandList::CopyTextureToReadback(Texture& texture, const ReadbackBuffer& readback)
    {
        // 3D テクスチャは、CreateForBuffer で作った全体の大きさのバッファへ、行を 256 バイトに揃えて写す。
        const uint32_t depth = texture.GetDepth();
        uint32_t row_pitch = readback.GetRowPitch();
        if (depth > 1)
        {
            row_pitch = (texture.GetWidth() * GetBytesPerPixel(texture.GetFormat()) + 255u) & ~255u;
            Check(readback.GetBufferSize() >= static_cast<uint64_t>(row_pitch) * texture.GetHeight() * depth,
                  "3D の読み戻しのバッファが小さい");
        }
        else
        {
            Check(texture.GetWidth() == readback.GetWidth() && texture.GetHeight() == readback.GetHeight(),
                  "読み戻しのバッファとテクスチャの大きさが違う");
        }
        this->Transition(texture, D3D12_RESOURCE_STATE_COPY_SOURCE);

        D3D12_TEXTURE_COPY_LOCATION destination = {};
        destination.pResource = readback.GetResource();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        destination.PlacedFootprint.Footprint.Format = Detail::ToDxgiFormat(texture.GetFormat());
        destination.PlacedFootprint.Footprint.Width = texture.GetWidth();
        destination.PlacedFootprint.Footprint.Height = texture.GetHeight();
        destination.PlacedFootprint.Footprint.Depth = depth;
        destination.PlacedFootprint.Footprint.RowPitch = row_pitch;

        D3D12_TEXTURE_COPY_LOCATION source = {};
        source.pResource = texture.GetResource();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;

        this->list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }

    void CommandList::CopyTextureRegionToReadback(Texture& texture, uint32_t x, uint32_t y,
                                                  const ReadbackBuffer& readback)
    {
        Check(x + readback.GetWidth() <= texture.GetWidth() && y + readback.GetHeight() <= texture.GetHeight(),
              "読み戻しの領域がテクスチャの外");
        Check(readback.GetBytesPerPixel() == GetBytesPerPixel(texture.GetFormat()),
              "読み戻しのバッファとテクスチャの画素の大きさが違う");
        this->Transition(texture, D3D12_RESOURCE_STATE_COPY_SOURCE);

        D3D12_TEXTURE_COPY_LOCATION destination = {};
        destination.pResource = readback.GetResource();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        destination.PlacedFootprint.Footprint.Format = Detail::ToDxgiFormat(texture.GetFormat());
        destination.PlacedFootprint.Footprint.Width = readback.GetWidth();
        destination.PlacedFootprint.Footprint.Height = readback.GetHeight();
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = readback.GetRowPitch();

        D3D12_TEXTURE_COPY_LOCATION source = {};
        source.pResource = texture.GetResource();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;

        const D3D12_BOX box = {x, y, 0, x + readback.GetWidth(), y + readback.GetHeight(), 1};
        this->list->CopyTextureRegion(&destination, 0, 0, 0, &source, &box);
    }

    void CommandList::CopyDepthPixelToReadback(Texture& depth, uint32_t x, uint32_t y, const ReadbackBuffer& readback)
    {
        Check(depth.GetFormat() == Format::D32FloatS8X24Uint, "深度の読み戻しは D32FloatS8X24Uint だけ");
        Check(x < depth.GetWidth() && y < depth.GetHeight(), "読み戻しの画素が深度テクスチャの外");
        Check(readback.GetWidth() == 1 && readback.GetHeight() == 1 && readback.GetBytesPerPixel() == sizeof(float),
              "深度の読み戻しのバッファは 1 x 1 の 4 バイト");
        this->Transition(depth, D3D12_RESOURCE_STATE_COPY_SOURCE);

        D3D12_TEXTURE_COPY_LOCATION destination = {};
        destination.pResource = readback.GetResource();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Offset = 0;
        // 深度の面（面 0）は R32_FLOAT として写す。
        destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32_FLOAT;
        destination.PlacedFootprint.Footprint.Width = 1;
        destination.PlacedFootprint.Footprint.Height = 1;
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = readback.GetRowPitch();

        D3D12_TEXTURE_COPY_LOCATION source = {};
        source.pResource = depth.GetResource();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;

        const D3D12_BOX box = {x, y, 0, x + 1, y + 1, 1};
        this->list->CopyTextureRegion(&destination, 0, 0, 0, &source, &box);
    }

    void CommandList::CopyStencilToReadback(Texture& depth, uint32_t x, uint32_t y, const ReadbackBuffer& readback)
    {
        Check(depth.GetFormat() == Format::D32FloatS8X24Uint, "ステンシルの読み戻しは D32FloatS8X24Uint だけ");
        const uint32_t width = readback.GetWidth();
        const uint32_t height = readback.GetHeight();
        Check(x < depth.GetWidth() && y < depth.GetHeight() && width <= depth.GetWidth() - x &&
                  height <= depth.GetHeight() - y,
              "読み戻しの範囲が深度テクスチャの外");
        this->Transition(depth, D3D12_RESOURCE_STATE_COPY_SOURCE);

        // 1 画素 1 バイト（R8_UINT）で、読み戻しのバッファの行の間隔のまま書く。
        D3D12_TEXTURE_COPY_LOCATION destination = {};
        destination.pResource = readback.GetResource();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UINT;
        destination.PlacedFootprint.Footprint.Width = width;
        destination.PlacedFootprint.Footprint.Height = height;
        destination.PlacedFootprint.Footprint.Depth = 1;
        destination.PlacedFootprint.Footprint.RowPitch = readback.GetRowPitch();

        // ステンシルの面は面 1（ミップ 1 枚、配列 1 枚なので、サブリソースの番号も 1）。
        D3D12_TEXTURE_COPY_LOCATION source = {};
        source.pResource = depth.GetResource();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 1;

        const D3D12_BOX box = {x, y, 0, x + width, y + height, 1};
        this->list->CopyTextureRegion(&destination, 0, 0, 0, &source, &box);
    }

    void CommandList::CopyBufferToTexture(const Buffer& buffer, uint64_t offset, Texture& texture, uint32_t subresource,
                                          const SubresourceFootprint& footprint, uint32_t x, uint32_t y)
    {
        this->Transition(texture, D3D12_RESOURCE_STATE_COPY_DEST);
        RecordCopyToTexture(*this->list.Get(), *buffer.GetResource(), offset, texture, subresource, footprint, x, y);
    }

    void CommandList::CopyUploadToTexture(const UploadRingBuffer& ring, const UploadAllocation& allocation,
                                          Texture& texture, uint32_t subresource, const SubresourceFootprint& footprint,
                                          uint32_t x, uint32_t y)
    {
        this->Transition(texture, D3D12_RESOURCE_STATE_COPY_DEST);
        RecordCopyToTexture(*this->list.Get(), *ring.GetResource(), allocation.offset, texture, subresource, footprint,
                            x, y);
    }

    namespace
    {
        // 作ったまま（COMMON）の DEFAULT バッファへ書き、SRV で読む状態へ遷移させる。
        void RecordCopyToDefaultBuffer(ID3D12GraphicsCommandList& list, ID3D12Resource& source, uint64_t source_offset,
                                       Buffer& destination, uint64_t size, uint32_t& emitted_barriers)
        {
            Check(destination.GetDesc().heap == BufferHeap::Default, "DEFAULT ヒープでないバッファへ写した");
            Check(size > 0 && size <= destination.GetSize(), "バッファへ写す大きさが合わない");
            D3D12_RESOURCE_BARRIER barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = destination.GetResource();
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
            list.ResourceBarrier(1, &barrier);
            ++emitted_barriers;
            list.CopyBufferRegion(destination.GetResource(), 0, &source, source_offset, size);
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter =
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            list.ResourceBarrier(1, &barrier);
            ++emitted_barriers;
        }
    }

    void CommandList::CopyBufferToDefaultBuffer(const Buffer& src, uint64_t src_offset, Buffer& dst, uint64_t size)
    {
        RecordCopyToDefaultBuffer(*this->list.Get(), *src.GetResource(), src_offset, dst, size, this->emitted_barriers);
    }

    void CommandList::CopyUploadToDefaultBuffer(const UploadRingBuffer& ring, const UploadAllocation& allocation,
                                                Buffer& dst, uint64_t size)
    {
        RecordCopyToDefaultBuffer(*this->list.Get(), *ring.GetResource(), allocation.offset, dst, size,
                                  this->emitted_barriers);
    }

    ID3D12GraphicsCommandList* CommandList::GetD3D12CommandList() const noexcept
    {
        return this->list.Get();
    }
}
