#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderPipeline/Passes/SurfaceCachePass.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class DescriptorHeap;
    class Device;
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

    // 1 フレームの入力。size、ray_count、temporal_smoothing、distance_fallback は
    // SurfaceCacheGlobalIllumination（Volume）の値を渡す。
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
            uint32_t light_capacity);
        ~SurfaceCache();
        SurfaceCache(const SurfaceCache&) = delete;
        SurfaceCache& operator=(const SurfaceCache&) = delete;

        // 画面のサンプルを入れ替える（作ったときの sample_capacity を超えた分は捨てる）。
        void SetSamples(std::span<const SurfaceCacheSample> samples);
        // 空の SH9（放射照度）。レイが何にも当たらなかったときに使う。初めは 0。
        void SetSkyIrradiance(const std::array<Float3, 9>& coefficients);

        // フレームの中で、RaytracingScene::Update のあとに呼ぶ。マテリアルとライトの表を詰め、フレームの番号を進める。
        void Prepare(const SurfaceCacheFrameInputs& inputs);
        // 4 つのパスを順に記録する。Prepare を呼んでいないフレームは何もしない。
        void Record(RenderHardwareInterface::CommandList& commands);
        // 同じ 4 つのパスを RenderGraph に足す。
        void AddPasses(RenderGraph::RenderGraph& graph);

        // パッチの表（PatchEntry が kPatchTableCapacity 個）。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetPatchBuffer() noexcept
        {
            return *this->patches;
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
        std::unique_ptr<RenderHardwareInterface::Buffer> material_table;
        std::unique_ptr<RenderHardwareInterface::Buffer> light_table;
        std::unique_ptr<RenderHardwareInterface::Buffer> sky_table;
        std::unique_ptr<SurfaceCachePass> allocate;
        std::unique_ptr<SurfaceCachePass> schedule;
        std::unique_ptr<SurfaceCachePass> trace;
        std::unique_ptr<SurfaceCachePass> evict;
        SurfaceCachePassConstants constants;
        uint32_t max_samples = 0;
        uint32_t max_rows = 0;
        uint32_t max_lights = 0;
        uint32_t sample_total = 0;
        uint32_t frame_index = 0;
        bool prepared = false;
        bool cleared = false;
    };
}
