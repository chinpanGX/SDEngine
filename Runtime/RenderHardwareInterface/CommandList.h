#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/BarrierMode.h"
#include "RenderHardwareInterface/QueueKind.h"
#include "RenderHardwareInterface/ResourceState.h"

struct ID3D12CommandAllocator;
struct ID3D12GraphicsCommandList;
struct ID3D12GraphicsCommandList4;
struct ID3D12GraphicsCommandList7;

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class RootSignature;
    class GraphicsPipelineState;
    class ComputePipelineState;
    class RaytracingPipeline;
    class BottomLevelAS;
    class TopLevelAS;
    class Device;
    class Buffer;
    class Texture;
    class ReadbackBuffer;
    class UploadRingBuffer;
    struct SubresourceFootprint;
    struct UploadAllocation;

    // 引数なしの Begin は、自分の 1 つのアロケータを使うので、前の記録を GPU が終えてから呼ぶ。複数フレームは
    // FrameResources が使う。
    // 各コマンドは、テクスチャを要る状態へ自動で遷移させる（呼び出し側が状態を覚えなくてよいように）。
    class CommandList
    {
      public:
        // kind が Compute のリストは、コンピュートのキューで実行する（描画とラスタの命令は使えない）。
        [[nodiscard]] static Result<std::unique_ptr<CommandList>> Create(Device& device,
                                                                         QueueKind kind = QueueKind::Direct);

        ~CommandList();
        CommandList(const CommandList&) = delete;
        CommandList& operator=(const CommandList&) = delete;

        [[nodiscard]] Result<void> Begin();
        // FrameResources が使い回すアロケータで記録を始める。アロケータは GPU が使い終え、Reset してあるものを渡す。
        [[nodiscard]] Result<void> Begin(ID3D12CommandAllocator& external_allocator);
        [[nodiscard]] Result<void> End();
        // End したあと、同じアロケータで、次のリストに記録を続ける。
        // End したリスト（End の直後の GetD3D12CommandList）は閉じたまま残るので、
        // 呼び出し側があとでまとめて実行に回せる。
        // Begin と違い、出したバリアの本数を数え続ける。
        // FrameResources が、フレームの途中でキューの間の待ち合わせを入れるために使う。
        // 次のリストは、足りないときだけ作り、次の Begin から使い回す。
        [[nodiscard]] Result<void> Restart(ID3D12CommandAllocator& reused_allocator);

        // バリアの出し方。既定は Legacy。Enhanced は Device::SupportsEnhancedBarriers が true
        // のときだけ選べる （Create で ID3D12GraphicsCommandList7
        // を取れなかったときも選べない）。記録の途中で切り替えない。
        void SetBarrierMode(BarrierMode mode);
        [[nodiscard]] BarrierMode GetBarrierMode() const noexcept;
        // Begin から今までに、実際に出したバリアの本数（遷移、エイリアス、Enhanced で最初に出す従来の遷移の合計）。
        [[nodiscard]] uint32_t GetEmittedBarrierCount() const noexcept;
        // Begin から今までに Draw を呼んだ回数（テストと計測用）。Restart では 0 に戻さない。
        [[nodiscard]] uint32_t GetDrawCount() const noexcept;

        // 従来の API で作ったままのテクスチャを、Enhanced のバリアを使える形へ、今の状態のまま移す。
        // Enhanced のとき、最初の遷移の前に 1 回だけ要る従来の遷移（COMMON を経由する）を、フレームのバリアとは別に先に
        // 済ませるために使う。Legacy のときと、移し済みのときは何もしない。
        void PrepareForEnhancedBarriers(Texture& texture);

        // state は D3D12_RESOURCE_STATES。
        void Transition(Texture& texture, uint32_t state);
        // 遷移の並びを、1 回の ResourceBarrier で出す。今の状態は各テクスチャが持つ。すでに after
        // の状態のものは出さず、 出したものはテクスチャの状態を更新する。RenderGraph
        // が、パスの前のバリアをまとめて出すために使う。
        void ResourceBarriers(std::span<const ResourceTransition> transitions);
        // 同じメモリに置いた before から after へ、メモリの持ち主を切り替える（エイリアスのバリア）。after
        // の中身は未定義 になる。
        void AliasingBarrier(Texture& before, Texture& after);
        // after と重なる範囲を使っていたすべてのリソース（相手が決まらないとき）から、after へ切り替える。
        void AliasingBarrierFromAll(Texture& after);
        // 中身を捨てる。Placed Resource を切り替えた直後の描画先の中身を決めるのに、クリアの代わりに使える。
        // texture は、描画先として使える状態（RenderTarget）にあるときに呼ぶ。
        void DiscardResource(Texture& texture);
        // シェーダ（ピクセルとそれ以外）から読む状態へ遷移させる。
        // d3d12.h を出さずに、RenderPipeline から使えるようにする。
        void TransitionToShaderResource(Texture& texture);
        void TransitionToUnorderedAccess(Texture& texture);
        void ClearRenderTarget(Texture& texture, const std::array<float, 4>& color);
        // DIRECTLY_INDEXED のルートシグネチャは、結びつけたヒープを求めるので SetPipeline より先に呼ぶ。
        void SetDescriptorHeaps(const DescriptorHeap& heap);
        // 最後に SetDescriptorHeaps で結んだヒープ（Begin で空に戻る。Restart は結び直す）。
        [[nodiscard]] const DescriptorHeap* GetBoundDescriptorHeap() const noexcept;
        void SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& target);
        // 深度つき。depth は Texture::CreateDepthStencil で作ったもの（深度の書き込みの状態にする）。
        void SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& target,
                         Texture& depth);
        // 描画先が複数（MRT。最大 8。GBuffer）のとき。targets の並びが、シェーダの SV_Target の番号と PSO の
        // 描画先の形式の並びになる。
        void SetPipeline(const RootSignature& root, const GraphicsPipelineState& pipeline,
                         std::span<Texture* const> targets, Texture& depth);
        // 深度の書き込みだけ（描画先なし。Depth Prepass）。
        void SetPipelineDepthOnly(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& depth);
        void SetStencilReference(uint32_t reference);
        // 深度を 0（Reverse-Z の最も遠い）、ステンシルを 0 にする。
        void ClearDepthStencil(Texture& depth);
        // 影の深度（CreateShadowMap）の slice 枚目を深度 0（Reverse-Z の最も遠い）にする。
        void ClearShadowMap(Texture& shadow_map, uint32_t slice);
        // 影の深度の slice 枚目に深度だけを書く（描画先なし）。
        void SetPipelineDepthOnly(const RootSignature& root, const GraphicsPipelineState& pipeline, Texture& shadow_map,
                                  uint32_t slice);
        // 左上が (x, y)、大きさが width x height のビューポートとシザー（アトラスの 1 枚のタイル）。
        void SetViewportAndScissorRect(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
        void SetRootConstants(std::span<const float> values);
        // テクスチャとサンプラの番号など、整数をそのまま渡す。
        void SetRootConstants(std::span<const uint32_t> values);
        void SetViewportAndScissor(uint32_t width, uint32_t height);
        // シザー矩形だけを変える（ビューポートはそのまま）。左上が (left, top)、右下は含まない。
        void SetScissor(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom);
        void Draw(uint32_t vertex_count);
        // コンピュートの PSO とルートシグネチャを結びつける。SetDescriptorHeaps のあとに呼ぶ。
        void SetComputePipeline(const RootSignature& root, const ComputePipelineState& pipeline);
        // SetRootConstants と同じ 24 個の定数を、コンピュートのルートに渡す。
        void SetComputeRootConstants(std::span<const uint32_t> values);
        void Dispatch(uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z);
        // DispatchRays の State Object とルートシグネチャ（コンピュートと同じもの）を結びつける。SetDescriptorHeaps の
        // あとに呼ぶ。ルート定数は SetComputeRootConstants で渡す。
        void SetRaytracingPipeline(const RootSignature& root, const RaytracingPipeline& pipeline);
        // pipeline のシェーダテーブルでレイ生成を width 個（1 次元）起こす。
        void DispatchRays(const RaytracingPipeline& pipeline, uint32_t width);
        // buffer の先頭から readback（ReadbackBuffer::CreateForBuffer で作ったもの）の大きさだけ写す。
        // buffer は allow_unordered_access で作ったもので、コンピュートが書いたあとに呼ぶ（UAV の状態から
        // コピー元の状態へ遷移させ、また UAV に戻す。作ったまま（COMMON）から UAV へ暗黙に昇格した状態として扱う）。
        void CopyBufferToReadback(Buffer& buffer, const ReadbackBuffer& readback);
        // CopyBufferToReadback の、状態を変えない版。buffer は、呼び出し側（Render Graph の宣言）がコピー元の状態に
        // してある。
        void CopyBufferToReadbackFromCopySource(Buffer& buffer, const ReadbackBuffer& readback);
        // バッファの状態を before から after へ遷移させる（バッファは今の状態を持たないので、呼び出し側が覚えて渡す）。
        // 同じ状態なら何もしない。
        void TransitionBuffer(Buffer& buffer, ResourceState before, ResourceState after);
        // UAV に書いたバッファを、あとのコンピュートが読み書きする前に、書き終えるのを待つ（UAV のバリア）。
        void UavBarrier(Buffer& buffer);
        // BLAS の構築を記録し、結果が書き終わるのを UAV バリアで待つ（ID3D12GraphicsCommandList4 が要る）。
        void BuildBottomLevelAS(BottomLevelAS& blas);
        // allow_update で作って構築した BLAS を、今の頂点バッファで refit する（FR-GI-06）。結果を読む前に
        // UAV バリアを出す。
        void UpdateBottomLevelAS(BottomLevelAS& blas);
        // TLAS を、slot の instance の表から構築する。BLAS の構築のあとに呼ぶ。結果を読む前に UAV バリアを出す。
        void BuildTopLevelAS(TopLevelAS& tlas, uint32_t slot);
        void CopyTextureToReadback(Texture& texture, const ReadbackBuffer& readback);
        // texture の (x, y) から readback の大きさの領域だけを写す（readback は ReadbackBuffer::Create(device, 幅,
        // 高さ, 形式) で作ったもの。形式は texture と同じ）。領域は texture の中に収める。
        void CopyTextureRegionToReadback(Texture& texture, uint32_t x, uint32_t y, const ReadbackBuffer& readback);
        // 深度テクスチャ（D32FloatS8X24Uint）の深度の面だけの (x, y) の 1 画素を、4 バイトの float として readback
        // へ写す（readback は 1 x 1、4 バイトの形式 R32Uint で作る）。深度は、コピー元の状態にする。
        void CopyDepthPixelToReadback(Texture& depth, uint32_t x, uint32_t y, const ReadbackBuffer& readback);
        // 深度テクスチャ（D32FloatS8X24Uint）のステンシルの面の、(x, y) から readback の幅 x 高さの範囲を写す
        // （テスト用。readback は 4 バイトの形式で作る）。各行の先頭から 1 画素 1
        // バイトで並ぶ。深度は、コピー元の状態にする。
        void CopyStencilToReadback(Texture& depth, uint32_t x, uint32_t y, const ReadbackBuffer& readback);
        // buffer の offset から、footprint の並びでテクスチャの 1 つのサブリソースへ写す。buffer はアップロード用で、
        // offset は 512 バイトの境目。テクスチャは自動でコピー先の状態にする。
        // x と y は、写す先の左上のテクセル。テクスチャの一部だけを書き換えるときに使う。
        void CopyBufferToTexture(const Buffer& buffer, uint64_t offset, Texture& texture, uint32_t subresource,
                                 const SubresourceFootprint& footprint, uint32_t x = 0, uint32_t y = 0);
        // アップロードのリングの allocation（offset が 512 バイトの境目）から、同じように写す。
        void CopyUploadToTexture(const UploadRingBuffer& ring, const UploadAllocation& allocation, Texture& texture,
                                 uint32_t subresource, const SubresourceFootprint& footprint, uint32_t x = 0,
                                 uint32_t y = 0);

        // DEFAULT ヒープのバッファ dst（作ったまま、1 回目の書き込み）へ、size バイト写し、シェーダから読む状態にする。
        // src は、アップロード用のバッファ（srcOffset から）か、リングの allocation。
        void CopyBufferToDefaultBuffer(const Buffer& src, uint64_t src_offset, Buffer& dst, uint64_t size);
        void CopyUploadToDefaultBuffer(const UploadRingBuffer& ring, const UploadAllocation& allocation, Buffer& dst,
                                       uint64_t size);

        [[nodiscard]] ID3D12GraphicsCommandList* GetD3D12CommandList() const noexcept;

      private:
        CommandList() = default;

        // Restart で切り替える先のリスト。先頭は Create で作ったもの。
        struct NativeList
        {
            Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
            Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList7> list7;
            Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> list4;
        };
        void UseNative(uint32_t index);

        std::vector<NativeList> natives;
        uint32_t native_index = 0;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        // 今記録しているリスト（natives[native_index] と同じもの）。
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        // Enhanced Barriers 用。取れなければ空。
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList7> list7;
        // DXR 用。取れなければ空。
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> list4;
        BarrierMode barrier_mode = BarrierMode::Legacy;
        uint32_t emitted_barriers = 0;
        uint32_t draw_count = 0;
        const DescriptorHeap* bound_heap = nullptr;
    };
}
