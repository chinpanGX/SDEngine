#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderPipeline/Passes/SurfaceCachePass.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class DescriptorHeap;
    class Device;
    class RaytracingPipeline;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderGraph
{
    class RenderGraph;
}

namespace SDEngine::RenderPipeline
{
    class MaterialCache;
    class RaytracingScene;
    struct GpuModel;
    struct RenderScene;

    // 画面に映る面の 1 点（Allocate の入力）。並びは SurfaceCacheCommon.hlsli の SurfaceCacheSample と同じ。
    struct SurfaceCacheSample
    {
        Float3 position;
        float distance = 0.0f;
        Float3 normal;
        uint32_t valid = 0;
    };
    static_assert(sizeof(SurfaceCacheSample) == 32);

    // Trace のレイの飛ばし方。ShaderExecutionReordering は SER（SM 6.9）の並べ替えを使うレイ生成シェーダの版
    // （DispatchRays）。どちらの版も読み書きとキュー（Compute）は同じ。
    enum class SurfaceCacheTraceMode : uint32_t
    {
        RayQuery = 0,
        ShaderExecutionReordering = 1,
    };

    // 使える版に直す。SER の並べ替えを使えない環境で ShaderExecutionReordering を選んだら RayQuery に戻す。
    [[nodiscard]] SurfaceCacheTraceMode ResolveSurfaceCacheTraceMode(
        SurfaceCacheTraceMode requested, RenderHardwareInterface::ShaderExecutionReorderingSupport support) noexcept;

    // 1 フレームの入力。size から patch_budget までは、ResolveSurfaceCacheSettings()（SurfaceCacheSettings.h）で
    // SurfaceCacheGlobalIllumination（Volume）から決めた値を渡す。
    struct SurfaceCacheFrameInputs
    {
        const RenderScene* scene = nullptr;
        RaytracingScene* raytracing = nullptr;
        uint32_t raytracing_slot = 0;
        std::span<const GpuModel> models;
        MaterialCache* materials = nullptr;
        Float3 camera_position;
        float size = 64.0f;
        uint32_t ray_count = 2;
        float temporal_smoothing = 0.9f;
        bool distance_fallback = false;
        // 蓄積の少ないパッチで ray_count に掛ける倍率。
        float warmup_multiplier = 4.0f;
        // 1 フレームで Trace するパッチの数の上限（パッチの表の容量で抑える）。
        uint32_t patch_budget = 16384;
    };

    // SCGI のキャッシュ本体。ワールド空間のパッチの表を持ち、Allocate、Schedule、Trace、Evict の
    // 4 つの compute で毎フレーム更新する。パッチの放射照度は間接光だけ（パッチ自身への直接光は入れない）。
    class SurfaceCache
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<SurfaceCache>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& descriptor_heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory, uint32_t sample_capacity, uint32_t row_capacity,
            uint32_t light_capacity, uint32_t patch_capacity,
            SurfaceCacheTraceMode trace_mode = SurfaceCacheTraceMode::RayQuery);
        ~SurfaceCache();
        SurfaceCache(const SurfaceCache&) = delete;
        SurfaceCache& operator=(const SurfaceCache&) = delete;

        // 画面のサンプルを入れ替える（作ったときの sample_capacity を超えた分は捨てる）。
        void SetSamples(std::span<const SurfaceCacheSample> samples);
        // GPU が GBuffer から書くサンプルの表（gpu_samples）を使う。次の Prepare から、SetSamples の表の代わりに読む。
        // count は表の先頭から読む数（容量で切る）。
        void UseGpuSamples(uint32_t count) noexcept;
        // gpu_samples を書ける状態にして UAV の番号を返す。書いたら EndGpuSampleWrite で読める状態に戻す。
        [[nodiscard]] uint32_t BeginGpuSampleWrite(RenderHardwareInterface::CommandList& commands);
        void EndGpuSampleWrite(RenderHardwareInterface::CommandList& commands);
        [[nodiscard]] uint32_t GetSampleCapacity() const noexcept
        {
            return this->max_samples;
        }
        // 空の SH9（放射照度）。レイが何にも当たらなかったときに使う。初めは 0。
        void SetSkyIrradiance(const std::array<Float3, 9>& coefficients);

        // フレームの中で、RaytracingScene::Update のあとに呼ぶ。マテリアルとライトの表を詰め、フレームの番号を進める。
        void Prepare(const SurfaceCacheFrameInputs& inputs);
        // キャッシュを捨てる（GI パネルの Reset Cache。FR-LGT-02）。次の Record の Allocate
        // の前に、パッチの表とハッシュ、 ジオメトリ、カウンタを 0 にする（作った直後と同じ RESET の道を通す）。
        void ResetCache() noexcept
        {
            this->cleared = false;
        }
        // 4 つのパスを順に記録する。Prepare を呼んでいないフレームは何もしない。
        void Record(RenderHardwareInterface::CommandList& commands);
        // 同じ 4 つのパスを RenderGraph に足す。
        void AddPasses(RenderGraph::RenderGraph& graph);
        // AddPasses の登録の本体。cache は実行のときだけ使うので、デバイス無しのテストは nullptr で登録だけを
        // 確かめる（Compile まで。Execute はしない）。
        static void AddPasses(RenderGraph::RenderGraph& graph, SurfaceCache* cache);

        // パッチの表の容量（2 のべき乗。Quality の段の容量。容量を変えるときは作り直す）。
        [[nodiscard]] uint32_t GetPatchCapacity() const noexcept
        {
            return this->patch_capacity;
        }
        // GI パネルの使用数（FR-DBG-11）の読み戻し用。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetCounterBuffer() noexcept
        {
            return *this->counters;
        }
        // パッチの表（PatchEntry が GetPatchCapacity() 個）。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetPatchBuffer() noexcept
        {
            return *this->patches;
        }
        // Create で使える版に直したあとの Trace の版。
        [[nodiscard]] SurfaceCacheTraceMode GetTraceMode() const noexcept
        {
            return this->trace_mode;
        }
        [[nodiscard]] uint32_t GetFrameIndex() const noexcept
        {
            return this->frame_index;
        }
        // 直近の Prepare で詰めた値（Resolve がパッチの表と SH9 の番号、カメラ、クリップマップの大きさを読む）。
        [[nodiscard]] const SurfaceCachePassConstants& GetConstants() const noexcept
        {
            return this->constants;
        }

      private:
        SurfaceCache();

        void RecordAllocate(RenderHardwareInterface::CommandList& commands);
        void RecordSchedule(RenderHardwareInterface::CommandList& commands);
        void RecordTrace(RenderHardwareInterface::CommandList& commands);
        void RecordEvict(RenderHardwareInterface::CommandList& commands);

        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        std::unique_ptr<RenderHardwareInterface::Buffer> patches;
        std::unique_ptr<RenderHardwareInterface::Buffer> geometry;
        std::unique_ptr<RenderHardwareInterface::Buffer> counters;
        std::unique_ptr<RenderHardwareInterface::Buffer> update_list;
        std::unique_ptr<RenderHardwareInterface::Buffer> sample_table;
        // GPU が書くサンプルの表（Default、UAV と SRV）。UseGpuSamples のときだけ Allocate が読む。
        std::unique_ptr<RenderHardwareInterface::Buffer> gpu_samples;
        std::unique_ptr<RenderHardwareInterface::Buffer> material_table;
        std::unique_ptr<RenderHardwareInterface::Buffer> light_table;
        std::unique_ptr<RenderHardwareInterface::Buffer> sky_table;
        std::unique_ptr<SurfaceCachePass> allocate;
        std::unique_ptr<SurfaceCachePass> schedule;
        std::unique_ptr<SurfaceCachePass> trace;
        std::unique_ptr<SurfaceCachePass> evict;
        // SER の版の Trace（TraceSer.hlsl）。trace_mode が ShaderExecutionReordering のときだけ作る。
        std::unique_ptr<RenderHardwareInterface::RaytracingPipeline> trace_reordered;
        const RenderHardwareInterface::RootSignature* root = nullptr;
        SurfaceCacheTraceMode trace_mode = SurfaceCacheTraceMode::RayQuery;
        SurfaceCachePassConstants constants;
        uint32_t max_samples = 0;
        uint32_t max_rows = 0;
        uint32_t max_lights = 0;
        uint32_t patch_capacity = 0;
        uint32_t sample_total = 0;
        uint32_t frame_index = 0;
        bool prepared = false;
        bool use_gpu_samples = false;
        uint32_t gpu_sample_count = 0;
        // gpu_samples の今の状態。0 は Common（作った直後）、1 は UnorderedAccess、2 は AllShaderResource。
        uint32_t gpu_sample_stage = 0;
        bool cleared = false;
    };
}
