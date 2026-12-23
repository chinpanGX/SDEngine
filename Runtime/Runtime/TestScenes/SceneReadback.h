#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/TestScenes.h"
#include "Runtime/TestScenes/TestSceneCommon.h"

// 読み戻した値の変換と、リファレンス・パストレーサでの描画。

namespace SDEngine::TestScenes
{
    // Scene Color（Rgba16Float）を、掛けてあった露出係数で割って、露出前の線形の RGB（float 3 つ）に戻す。
    // 露出の状態が無い（ポストプロセスを通らない）ときは割らない。バイト数が足りないときは空を返す。
    std::vector<float> DecodeSceneColor(const std::vector<uint8_t>& state, const std::vector<uint8_t>& color,
                                        uint32_t width, uint32_t height, bool has_exposure);
    ExposureReport MakeExposureReport(const std::vector<uint8_t>& state, const std::vector<uint8_t>& color,
                                      uint32_t width, uint32_t height,
                                      const RenderPipeline::ExposureSettings& settings);
    // Rg16Float のモーションベクトルを Rgba8（R = 0.5 + 倍率 * x、G = 0.5 + 倍率 * y、B = 0、A = 1）にする。
    std::vector<uint8_t> EncodeMotionVectors(const std::vector<uint8_t>& source, uint32_t width, uint32_t height);
    // リファレンス・パストレーサで、目標の spp まで蓄積して float の RGBA（RGB が平均、A が
    // spp）を返す。
    Result<std::vector<float>> RenderPathTraced(Rhi::Device& device, Rhi::DescriptorHeap& heap,
                                                Rhi::FrameResources& frames, const RenderPipeline::RenderScene& scene,
                                                std::span<const RenderPipeline::GpuModel> models,
                                                RenderPipeline::MaterialCache& materials,
                                                const TestSceneRequest& request, uint32_t width, uint32_t height);
} // namespace SDEngine::TestScenes
