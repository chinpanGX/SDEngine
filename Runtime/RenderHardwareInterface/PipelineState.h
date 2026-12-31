#pragma once
#include <memory>
#include <optional>
#include <span>
#include <wrl/client.h>
#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

struct ID3D12PipelineState;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class RootSignature;
    struct ShaderBinary;

    // 深度の比較。Reverse-Zなので、近いほど大きい。
    enum class DepthCompare : uint32_t
    {
        Greater,
        // Depth Prepass の深度と同じ値の画素だけを描く（GBuffer）。
        Equal,
        // Greater の逆。シーンの物の裏に隠れた画素だけを描く。
        LessEqual,
    };

    // ステンシルの使い方。ステンシルの参照値は CommandList::SetStencilReference で決める。
    enum class StencilMode : uint32_t
    {
        None,
        // 深度テストを通った画素のステンシルを、参照値で置き換える（トゥーンの印を書く）。
        WriteReference,
        // ステンシルが参照値と等しい画素だけを描く。ステンシルは書き換えない。
        TestEqualReference,
    };

    // 三角形の塗り方。Wireframe は三角形の辺だけを描く（Wireframe 表示用）。
    enum class FillMode : uint32_t
    {
        Solid,
        Wireframe,
    };

    struct GraphicsPipelineOptions
    {
        // 値があるときは、その形式の深度で Reverse-Z の深度テストをする（比較は depth_compare、書き込みは
        // depth_write）。 無いときは深度を使わない。
        std::optional<Format> depth_format;
        DepthCompare depth_compare = DepthCompare::Greater;
        StencilMode stencil = StencilMode::None;
        // true なら裏面も描く（カリングなし）。既定は裏面を捨てる（表は時計回り）。
        bool double_sided = false;
        // true なら表面を捨てて裏面だけ描く（アウトライン用）。double_sided と同時には使わない。
        bool cull_front = false;
        // false なら深度に書かない（深度テストだけする。グリッドなどのオーバーレイ用）。depth_format
        // があるときだけ意味がある。
        bool depth_write = true;
        // true なら、出力をアルファでブレンドする（色は src * a + dst * (1 - a)。描く先のアルファは変えない）。
        bool alpha_blend = false;
        // true なら、Premultiplied Alpha でブレンドする（色は src + dst * (1 - a)。src は a
        // を掛けて出力する）。 alpha_blend と同時には使わない。描く先のアルファは変えない。
        bool premultiplied_alpha = false;
        // true なら、加算でブレンドする（色は src + dst。src は a を掛けて出力する）。描く先のアルファは変えない。
        bool additive_blend = false;
        // true なら、乗算でブレンドする（色は dst * src）。描く先のアルファは変えない。
        // alpha_blend、premultiplied_alpha、additive_blend、multiply_blend は、2 つ以上を同時に使わない。
        bool multiply_blend = false;
        // true なら、描く先のアルファを「下の色が残っている割合」として減らす。alpha_blend と premultiplied_alpha は
        // dst.a * (1 - src.a)。multiply_blend は dst.a * src.a（シェーダが、残す割合をアルファに出す。色ごとの割合は
        // 1 つのアルファに持てないので、近似になる）。additive_blend は下の色を残すので、変えない。
        // ブレンドの指定が無ければ、何もしない。
        bool attenuate_destination_alpha = false;
        // true なら、描く先のアルファを重みにして足す（色は src * dst.a + dst）。描く先のアルファは変えない。
        // ほかのブレンドの指定と同時には使わない。
        bool destination_alpha_additive = false;
        // ラスタライザの深度バイアス（影の深度を描く PSO 用。D3D12 の DepthBias と SlopeScaledDepthBias）。Reverse-Z
        // なので、奥へずらすには負の値を入れる。0 ならバイアスなし。
        int32_t depth_bias = 0;
        float slope_scaled_depth_bias = 0.0f;
        FillMode fill_mode = FillMode::Solid;
    };

    class GraphicsPipelineState
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<GraphicsPipelineState>> Create(Device& device,
                                                                                   const RootSignature& root,
                                                                                   const ShaderBinary& vertex,
                                                                                   const ShaderBinary& pixel,
                                                                                   Format format);
        [[nodiscard]] static Result<std::unique_ptr<GraphicsPipelineState>> Create(
            Device& device, const RootSignature& root, const ShaderBinary& vertex, const ShaderBinary& pixel,
            Format format, const GraphicsPipelineOptions& options);
        // 描画先が複数（MRT。最大 8）、または 0（深度だけ）の PSO。ブレンドは alpha_blend が描画先 0 にだけ効く。
        [[nodiscard]] static Result<std::unique_ptr<GraphicsPipelineState>> Create(
            Device& device, const RootSignature& root, const ShaderBinary& vertex, const ShaderBinary& pixel,
            std::span<const Format> color_formats, const GraphicsPipelineOptions& options);
        ~GraphicsPipelineState();
        GraphicsPipelineState(const GraphicsPipelineState&) = delete;
        GraphicsPipelineState& operator=(const GraphicsPipelineState&) = delete;
        [[nodiscard]] ID3D12PipelineState* Get() const noexcept
        {
            return this->handle.Get();
        }

      private:
        GraphicsPipelineState() = default;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> handle;
    };

    // コンピュートの PSO。ルートシグネチャは、グラフィックスと同じグローバル bindless のもの。
    // PipelineCache には、まだ載せない（Graphics 専用の設計のため）。
    class ComputePipelineState
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<ComputePipelineState>> Create(Device& device,
                                                                                  const RootSignature& root,
                                                                                  const ShaderBinary& compute);
        ~ComputePipelineState();
        ComputePipelineState(const ComputePipelineState&) = delete;
        ComputePipelineState& operator=(const ComputePipelineState&) = delete;
        [[nodiscard]] ID3D12PipelineState* Get() const noexcept
        {
            return this->handle.Get();
        }

      private:
        ComputePipelineState() = default;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> handle;
    };
}
