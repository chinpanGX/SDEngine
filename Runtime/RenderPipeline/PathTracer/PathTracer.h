#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderPipeline/PathTracer/PathTracerEnvironment.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class DescriptorHeap;
    class Device;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    class MaterialCache;
    class PathTracerPass;
    class RaytracingScene;
    struct GpuModel;

    enum class PathTracerMode : uint32_t
    {
        // 直接光と間接光のすべて。
        All = 0,
        // カメラから見える面の、拡散の間接光だけ（D-GI-07 の正解）。1 つ目の面では直接光と Emission を足さず、
        // 拡散のローブだけを引く。その拡散のレイがじかに当たった背景と Emission は直接光なので足さない。
        IndirectDiffuse = 1,
    };

    // 画素の代わりに、この点から余弦の分布でレイを飛ばす。出力は放射照度（全画素が同じ量の見積もり）。
    struct PathTracerProbe
    {
        Float3 position;
        Float3 normal;
    };

    struct PathTracerSettings
    {
        // 「無限」のバウンスの上限。
        static constexpr uint32_t kUnlimited = 256;

        PathTracerMode mode = PathTracerMode::All;
        // 目標のサンプルの数。
        uint32_t spp = 4096;
        uint32_t seed = 1;
        uint32_t max_bounces = kUnlimited;
        // 1 フレームに足すサンプルの数。16 だと Sponza 1920 x 1080 の間接拡散で 1 回のディスパッチが
        // 約 1.5 秒になり、GPU のタイムアウト（TDR、2 秒）に近いため 4 にした。
        uint32_t spp_per_frame = 4;
        std::optional<PathTracerProbe> probe;
    };

    // リファレンスのパストレーサ（FR-GI-02）。フレームごとに少しずつ蓄積する。
    // 蓄積のバッファは float4 の StructuredBuffer で、RGB が平均、A が spp。
    class PathTracer
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<PathTracer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_path, uint32_t width, uint32_t height, uint32_t max_rows,
            uint32_t max_lights);
        ~PathTracer();
        PathTracer(const PathTracer&) = delete;
        PathTracer& operator=(const PathTracer&) = delete;

        // 1 フレーム分を足す。シーン、カメラ、環境、設定のどれかが前と違えば、蓄積をやり直す。
        // raytracing は、同じフレームまでに Update を済ませておく。MaterialCache::Find を呼ぶので、
        // FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。目標の spp に届いたあとは何もしない。
        [[nodiscard]] Result<void> Render(RenderHardwareInterface::CommandList& commands, const RenderScene& scene,
                                          const PathTracerEnvironment& environment, RaytracingScene& raytracing,
                                          uint32_t slot, std::span<const GpuModel> models, MaterialCache& materials,
                                          const PathTracerSettings& settings);

        [[nodiscard]] bool IsConverged() const noexcept
        {
            return this->target_spp != 0 && this->sample_count >= this->target_spp;
        }
        [[nodiscard]] uint32_t GetSampleCount() const noexcept
        {
            return this->sample_count;
        }
        [[nodiscard]] uint32_t GetWidth() const noexcept
        {
            return this->width;
        }
        [[nodiscard]] uint32_t GetHeight() const noexcept
        {
            return this->height;
        }
        // width x height の float4（RGB が平均、A が spp）。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetAccumulation() noexcept
        {
            return *this->accumulation;
        }

      private:
        PathTracer() = default;

        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        std::unique_ptr<PathTracerPass> pass;
        std::unique_ptr<RenderHardwareInterface::Buffer> accumulation;
        std::unique_ptr<RenderHardwareInterface::Buffer> material_table;
        std::unique_ptr<RenderHardwareInterface::Buffer> light_table;
        std::unique_ptr<RenderHardwareInterface::Buffer> scene_buffer;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t max_rows = 0;
        uint32_t max_lights = 0;
        uint32_t sample_count = 0;
        uint32_t target_spp = 0;
        // 前のフレームに GPU へ送った内容（表と設定）。違えば蓄積をやり直す。
        std::vector<std::byte> state;
    };
}
