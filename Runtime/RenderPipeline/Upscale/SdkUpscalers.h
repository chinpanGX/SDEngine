#pragma once

#include "RenderPipeline/Upscale/IUpscaler.h"

namespace SDEngine::RenderPipeline
{
    // SDK を同梱しない方式（FSR、DLSS、XeSS）の空の実装。IsAvailable は常に false で、選ばれないので
    // AddUpscalePass は呼ばれない。呼ばれたときは、入力をそのまま返す（大きさは変わらない）。
    // shortcut: SDK を同梱していないので空。SDK を足すとき（Arm64
    // のバイナリが出たとき）に、方式ごとのファイルに分けて実装する。
    template <UpscalerKind KIND> class SdkUpscaler final : public IUpscaler
    {
      public:
        [[nodiscard]] UpscalerKind GetKind() const noexcept override
        {
            return KIND;
        }
        [[nodiscard]] bool IsAvailable() const noexcept override
        {
            return false;
        }
        [[nodiscard]] RenderGraph::TextureHandle AddUpscalePass(RenderGraph::RenderGraph&, PostProcessViewState&,
                                                                const UpscaleInputs& inputs) override
        {
            return inputs.scene_color;
        }
    };

    using FsrUpscaler = SdkUpscaler<UpscalerKind::Fsr>;
    using DlssUpscaler = SdkUpscaler<UpscalerKind::Dlss>;
    using XessUpscaler = SdkUpscaler<UpscalerKind::Xess>;
}
