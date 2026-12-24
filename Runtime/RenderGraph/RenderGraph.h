#pragma once

#include <concepts>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Assert.h"
#include "Core/Result.h"
#include "RenderGraph/PassFunction.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderGraph/RenderGraphSnapshot.h"
#include "RenderHardwareInterface/BarrierMode.h"
#include "RenderHardwareInterface/ResourceState.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class FrameResources;
    class GpuMarkers;
    class Texture;
    class TopLevelAS;
}

namespace SDEngine::RenderGraph
{
    class GpuTimer;
    class TransientResourcePool;

    // execute のキャプチャの上限（バイト）。06 以降のパスで足りなくなったら、理由をここに書いて上げる。
    inline constexpr uint32_t PASS_FUNCTION_CAPACITY = 64;
    using ExecuteFunction = Detail::PassFunction<PASS_FUNCTION_CAPACITY>;

    // パスの枠。フレームをまたいで使い回し、名前と並びの容量を残す（毎フレームのヒープ確保を避ける）。
    struct RenderPass
    {
        std::string name;
        std::vector<ResourceUse> reads;
        std::vector<ResourceUse> writes;
        std::vector<TextureHandle> creates;
        bool allow_culling = true;
        // カリングの根。取り込んだリソースに書くパスと、AllowPassCulling(false) のパス。
        bool is_root = false;
        // 宣言したキュー。実際に使うキューは CompiledGraph::pass_queue。
        QueueType queue = QueueType::Graphics;
        ExecuteFunction execute;
    };

    // リソースの枠。パスの枠と同じく使い回す。
    struct ResourceRecord
    {
        std::string name;
        TextureDesc desc;
        bool is_imported = false;
        // Texture のほかは、いつも取り込んだもの（グラフは、バッファと TLAS を作らない）。
        ResourceKind kind = ResourceKind::Texture;
        RenderHardwareInterface::Texture* imported_texture = nullptr;
        RenderHardwareInterface::Buffer* imported_buffer = nullptr;
        RenderHardwareInterface::TopLevelAS* imported_acceleration_structure = nullptr;
        // 取り込んだものだけ。ImportedTextureDesc、ImportedBufferDesc と同じ。TLAS は使わない。
        RenderHardwareInterface::ResourceState initial_state = RenderHardwareInterface::ResourceState::Common;
        RenderHardwareInterface::ResourceState final_state = RenderHardwareInterface::ResourceState::Common;
    };

    // pass は、depends_on のパス（登録の順で前）が書いたリソースを読む。
    struct PassDependency
    {
        uint32_t pass = 0;
        uint32_t depends_on = 0;
    };

    // リソースの状態の遷移の計画。before は計画のうえの前の状態で、Execute は、テクスチャでは実物の今の状態から
    // 出す。バッファは実物が状態を持たないので、before をそのまま使う。resource は、種類によらないリソースの番号。
    // before と after が同じものは、状態を変えずに書き終わりを待つ UAV のバリア（TLAS の構築と読みのあいだ）。
    struct PlannedBarrier
    {
        TextureHandle resource;
        RenderHardwareInterface::ResourceState before = RenderHardwareInterface::ResourceState::Common;
        RenderHardwareInterface::ResourceState after = RenderHardwareInterface::ResourceState::Common;

        [[nodiscard]] bool IsUavBarrier() const noexcept
        {
            return this->before == this->after;
        }
    };

    // CompiledGraph::barriers の中の、連続した範囲。
    struct BarrierRange
    {
        uint32_t first = 0;
        uint32_t count = 0;
    };

    // キューの間の同期。signal_queue が signal_position の仕事を終えたら知らせ、wait_queue が wait_position の仕事の
    // 前に待つ。位置は pass_order の位置。Graphics の仕事は、Graphics のパスと、すべての位置のバリアとエイリアス
    // （Compute のパスの前のものも Graphics で出す）。Compute の仕事は、Compute のパス。wait_position が
    // pass_order.size() のものは、フレームの終わりに Graphics が Compute を待つ合流。
    struct QueueSync
    {
        QueueType signal_queue = QueueType::Graphics;
        QueueType wait_queue = QueueType::Compute;
        uint32_t signal_position = 0;
        uint32_t wait_position = 0;
    };

    // Compile() が作る実行の計画。CPU だけで作り、GPU のリソースは作らない。
    struct CompiledGraph
    {
        static constexpr uint32_t NO_TRANSIENT = 0xFFFFFFFFu;

        // 実行するパスの番号。登録した順（並べ替えない）。カリングされたパスは入らない。
        std::vector<uint32_t> pass_order;
        // パスの番号ごとの、カリングされたかの印（1 ならカリング。登録したすべてのパスの分）。
        std::vector<uint8_t> pass_culled;
        // パスの依存。各パスが読むリソースを最後に書いた、前のパス（カリング、バリア、Async Compute が使う）。
        std::vector<PassDependency> dependencies;
        // 遷移の計画。pass_order の位置ごとの範囲がパスの前の分、final_barrier_range が最後に取り込んだリソースを
        // 最後の状態へ戻す分。
        std::vector<PlannedBarrier> barriers;
        std::vector<BarrierRange> pass_barrier_ranges;
        BarrierRange final_barrier_range;
        // パスの番号ごとの、実際に使うキュー（登録したすべてのパスの分）。Async Compute を切ると、すべて Graphics。
        std::vector<QueueType> pass_queue;
        // キューの間の同期。wait_position の順。Compute のパスが無ければ空。
        std::vector<QueueSync> queue_syncs;
        // バリアの方式と、出すバリアの本数。Compile は、計画から遷移の本数を見積もる（Enhanced は
        // Sync / Access / Layout がすべて同じ遷移を数えない。エイリアスと従来の遷移は数えない）。Execute
        // のあとは、CommandList が実際に出した本数（エイリアスと、Enhanced で最初に出す従来の遷移を含む）に置き換わる。
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
        uint32_t emitted_barrier_count = 0;
        // TransientResourcePool に用意させるリソースの記述子。並びはリソースの番号の順。
        std::vector<TextureDesc> transient_descs;
        // リソースの番号から transient_descs の添字を引く。取り込んだものは NO_TRANSIENT。
        std::vector<uint32_t> transient_index_of_resource;
        // transient_descs と同じ並びの寿命（GetExecutionList の位置の範囲）。
        std::vector<TransientLifetime> transient_lifetimes;

        // Execute が回す、実行するパスの番号の一覧（pass_order と同じ）。
        [[nodiscard]] std::span<const uint32_t> GetExecutionList() const noexcept
        {
            return this->pass_order;
        }

        // パスが、どの根にも届かずカリングされたか。pass は登録の番号。
        [[nodiscard]] bool IsCulled(uint32_t pass) const
        {
            Check(pass < this->pass_culled.size(), "コンパイルの結果に無いパスの番号を使った");
            return this->pass_culled[pass] != 0;
        }

        // 計画を作る途中の作業場所（フレームごとに確保しないよう、容量を残す）。
        std::vector<uint32_t> scratch_last_writer;
        std::vector<uint8_t> scratch_resource_live;
        std::vector<RenderHardwareInterface::ResourceState> scratch_state;
        std::vector<RenderHardwareInterface::ResourceState> scratch_pass_state;
        std::vector<uint32_t> scratch_pass_stamp;
        std::vector<TransientLifetime> scratch_resource_lifetimes;
    };

    // 登録 → コンパイル → 実行。登録とコンパイルはデバイス無しで動く。
    class RenderGraph
    {
      public:
        RenderGraph() = default;
        RenderGraph(const RenderGraph&) = delete;
        RenderGraph& operator=(const RenderGraph&) = delete;

        // setup は登録のときにすぐ呼ぶ。execute はとっておいて、Execute のときに呼ぶ。
        // execute に渡したいものは、値でキャプチャするか、グラフより長く生きるものを参照する（setup のローカルは
        // 使えない）。名前は使い回す枠の std::string
        // に代入する（受け取って中に持つものは値で受ける決まりの例外。毎フレームの確保を避けるため）。
        template <typename Setup, typename Execute>
            requires std::invocable<Setup&, RenderGraphBuilder&> && std::invocable<Execute&, RenderGraphContext&>
        void AddPass(std::string_view name, Setup&& setup, Execute&& execute)
        {
            RenderPass& pass = this->BeginPass(name);
            RenderGraphBuilder builder(*this, pass);
            setup(builder);
            pass.execute.Assign(std::forward<Execute>(execute));
        }

        // グラフの外のテクスチャ（出力先）を、記述子だけで宣言する。実物は SetImportedTexture で結ぶ。
        [[nodiscard]] TextureHandle ImportTexture(std::string_view name, const ImportedTextureDesc& desc);
        // 実物は、記述子と大きさと形式が同じものを、Execute より前に結ぶ。Execute のあいだ生きていること。
        void SetImportedTexture(TextureHandle handle, RenderHardwareInterface::Texture& texture);
        // グラフの外のバッファを、記述子だけで宣言する。読み書きを宣言したパスだけが、別のキューと順番を守る。
        [[nodiscard]] BufferHandle ImportBuffer(std::string_view name, const ImportedBufferDesc& desc);
        // 実物は、記述子の initial_state にしたものを、Execute より前に結ぶ。Execute のあいだ生きていること。
        // 結んでいなければ、Execute は E_INVALIDARG を返す。
        void SetImportedBuffer(BufferHandle handle, RenderHardwareInterface::Buffer& buffer);
        // グラフの外の TLAS を宣言する。使い方は Access::AccelerationStructureRead と AccelerationStructureWrite。
        [[nodiscard]] BufferHandle ImportAccelerationStructure(std::string_view name);
        // 実物は Execute より前に結ぶ。結んでいなければ、Execute は E_INVALIDARG を返す。
        void SetImportedAccelerationStructure(BufferHandle handle,
                                              RenderHardwareInterface::TopLevelAS& acceleration_structure);

        // 実行の計画を作る。戻り値は、次の Reset か Compile まで有効。カリングも行う。
        const CompiledGraph& Compile();

        // Compile の結果（実行の一覧、パスごとのカリングの印）。Compile のあとに呼ぶ。
        [[nodiscard]] const CompiledGraph& GetCompiledGraph() const;

        // 各パスの前に、そのパスのバリアをまとめて 1 回で出し、最後に取り込んだリソースを final_state へ戻す。
        // 結んでいない取り込みのテクスチャや、記述子と違う実物は、プログラムのバグとして Check で止める。
        // Compile のあとに呼ぶ。
        // 実行するパスごとに、マーカーとタイムスタンプを、パスの前のバリアより前から execute の後まで入れる
        // （バリアの時間もパスに含める）。markers と timer はフレームを持つ側が持ち、timer は
        // BeginFrame のあと EndFrame の前に渡す。
        [[nodiscard]] Result<void> Execute(TransientResourcePool& pool, RenderHardwareInterface::CommandList& commands,
                                           RenderHardwareInterface::GpuMarkers& markers, GpuTimer& timer);
        // Async Compute 版。Compute のパスを frames のコンピュートのリストで記録し、queue_syncs の位置で
        // キューの間の待ち合わせを入れる。上の 1 本のリストの版は、queue_syncs を無視してすべてを commands で実行する。
        // バリアとエイリアスはすべてグラフィックスのリストで出す。最後に Compute を合流させてから final の遷移を出す。
        // 待ち合わせでグラフィックスのリストを出し直すので、パイプラインとルートシグネチャは各パスが結び直す
        // （記述子ヒープは CommandList::Restart が結び直す）。
        [[nodiscard]] Result<void> Execute(TransientResourcePool& pool, RenderHardwareInterface::FrameResources& frames,
                                           RenderHardwareInterface::GpuMarkers& markers, GpuTimer& timer);

        // Compile
        // のあとのグラフの情報（カリングされたパスも含む）。構成が変わったときだけ呼ぶ前提で、確保する。
        [[nodiscard]] RenderGraphSnapshot CaptureSnapshot() const;

        // バリアの方式（既定は Legacy）。Compile の前に呼ぶ。Compile が方式ごとの本数を数える。出し方の違いは
        // CommandList の中にあり、遷移（barriers）の計画と Execute は方式を知らない。
        // キューの間の同期（queue_syncs）の計画は、方式で変わる。Enhanced のときだけ、Layout が変わらない
        // 読みどうしの遷移を、Compute の読みを待たずに出す。
        // 前提: Execute に渡す CommandList と同じ方式にする。ここを Enhanced、CommandList を Legacy にすると、
        // Compute が読んでいる最中に従来の状態遷移が出て、同期が足りなくなる。
        void SetBarrierMode(RenderHardwareInterface::BarrierMode mode) noexcept;

        // Async Compute（既定は有効）。切ると、Compute を選んだパスも Graphics で実行し、キューの間の同期を作らない。
        // Compile の前に呼ぶ。
        void SetAsyncComputeEnabled(bool enabled) noexcept;

        // パスとリソースの宣言（名前、読み書き、使い方、カリングの設定）から求める値。同じ構成なら同じ値で、
        // ヒープを確保しない（毎フレーム呼ぶ）。Compile の前でも呼べる。
        [[nodiscard]] uint64_t GetStructureHash() const noexcept;

        // 次のフレームのために空にする。枠と容量は残す。
        void Reset();

        [[nodiscard]] uint32_t GetPassCount() const noexcept;
        [[nodiscard]] const RenderPass& GetPass(uint32_t index) const;
        [[nodiscard]] uint32_t GetResourceCount() const noexcept;
        [[nodiscard]] const ResourceRecord& GetResource(TextureHandle handle) const;

      private:
        friend class RenderGraphBuilder;
        friend class RenderGraphContext;

        RenderPass& BeginPass(std::string_view name);
        TextureHandle AddTransientResource(std::string_view name, const TextureDesc& desc);
        [[nodiscard]] bool IsValidHandle(TextureHandle handle) const noexcept;
        BufferHandle AddImportedResource(std::string_view name, ResourceKind kind, const ImportedBufferDesc& desc);
        [[nodiscard]] bool IsImported(TextureHandle handle) const;
        // 取り込みと一時リソースの実物を、リソースの番号の順に引く。
        [[nodiscard]] Result<void> ResolveResources(TransientResourcePool& pool);
        void EmitBarriers(RenderHardwareInterface::CommandList& commands, const BarrierRange& range);
        // position の位置で最初に使うトランジェントの、エイリアスのバリアと中身の決定。
        void EmitAliasing(RenderHardwareInterface::CommandList& commands, TransientResourcePool& pool,
                          uint32_t position);

        // 枠は壊さずに数だけ戻す（std::string の容量を、次のフレームで使うため）。
        std::vector<RenderPass> passes;
        uint32_t pass_count = 0;
        std::vector<ResourceRecord> resources;
        uint32_t resource_count = 0;
        CompiledGraph compiled;
        bool is_compiled = false;
        RenderHardwareInterface::BarrierMode barrier_mode = RenderHardwareInterface::BarrierMode::Legacy;
        bool async_compute_enabled = true;
        std::vector<RenderHardwareInterface::Texture*> resolved_textures;
        std::vector<uint32_t> resolved_srv_indices;
        std::vector<RenderHardwareInterface::ResourceTransition> transitions;
    };
}
