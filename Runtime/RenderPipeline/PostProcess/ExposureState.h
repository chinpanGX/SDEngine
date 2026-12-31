#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

#include "Core/Result.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/ResourceState.h"

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class CommandList;
    class ComputePipelineState;
    class DescriptorHeap;
    class Device;
    class ReadbackBuffer;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    class VolumeStack;

    // 露出のバッファの並び（Shaders/Exposure.hlsli の EXPOSURE_OFFSET_* と同じ）。バイトアドレスのバッファ。
    inline constexpr uint32_t EXPOSURE_OFFSET_CURRENT = 0; // 次のフレームの照明が掛ける係数（0 は未初期化）
    inline constexpr uint32_t EXPOSURE_OFFSET_USED = 4;    // このフレームの照明が掛けた係数
    inline constexpr uint32_t EXPOSURE_OFFSET_EV = 8;      // 現在の EV
    inline constexpr uint32_t EXPOSURE_OFFSET_INITIALIZED = 12;
    inline constexpr uint32_t EXPOSURE_OFFSET_UBER_SCALE = 16; // Uber が掛ける値（現在 / 使った * Post Exposure）
    inline constexpr uint32_t EXPOSURE_OFFSET_TARGET_EV = 20;  // 適応の目標の EV（ヒストグラムの表示が読む）
    inline constexpr uint32_t EXPOSURE_OFFSET_BINS = 32;
    // 0 に戻す前のビンの写し（Exposure Adapt が書き、ヒストグラムの表示が読む）。
    inline constexpr uint32_t EXPOSURE_OFFSET_DISPLAY_BINS = EXPOSURE_OFFSET_BINS + 128 * sizeof(uint32_t);
    // このフレームに塗った背景の色（float x 3。Exposure Adapt が書き、Uber が読む）。塗らないフレームは負の値。
    inline constexpr uint32_t EXPOSURE_OFFSET_BACKGROUND_COLOR = EXPOSURE_OFFSET_DISPLAY_BINS + 128 * sizeof(uint32_t);
    inline constexpr uint32_t EXPOSURE_BUFFER_SIZE = EXPOSURE_OFFSET_BACKGROUND_COLOR + 4 * sizeof(float);
    static_assert(EXPOSURE_OFFSET_DISPLAY_BINS == 544);
    static_assert(EXPOSURE_OFFSET_BACKGROUND_COLOR == 1056);

    // ヒストグラムの EV の範囲（128 ビンで等分する）。
    inline constexpr float EXPOSURE_HISTOGRAM_EV_MIN = -10.0f;
    inline constexpr float EXPOSURE_HISTOGRAM_EV_MAX = 20.0f;

    // 1 フレームの露出の設定。Volume の Exposure とカメラから作る（MakeExposureSettings）。
    struct ExposureSettings
    {
        int32_t mode = 2; // ExposureMode
        int32_t metering_mode = 2;
        float direct_ev = 0.0f; // Fixed なら Fixed Exposure、Physical Camera ならカメラの EV100
        float compensation = 0.0f;
        float limit_min = -1.0f;
        float limit_max = 14.0f;
        float low_percent = 40.0f;
        float high_percent = 90.0f;
        int32_t adaptation_mode = 1;
        float speed_dark_to_light = 3.0f;
        float speed_light_to_dark = 1.0f;
        float delta_seconds = 1.0f / 60.0f;
        float post_exposure_scale = 1.0f;
        // 露出を掛けずに Scene Color へ書いた背景の色（リニア RGB）。Uber が、この色の画素にだけ、照明が掛けた露出と
        // このフレームの露出の比を掛けない。背景を塗らないフレームは負の値（どの画素とも合わない）。
        std::array<float, 3> background_color = {-1.0f, -1.0f, -1.0f};
    };

    // Volume の Exposure（無効なら既定の Physical Camera）から設定を作る。未実装の項目（Mask、Procedural、Luminance
    // Source の ColorBuffer 以外、Curve Remapping）が使われたら、呼び出し側が持つフラグで警告を 1 回だけ出す。
    [[nodiscard]] ExposureSettings MakeExposureSettings(const VolumeStack& stack, float camera_ev100,
                                                        float delta_seconds, float post_exposure_scale,
                                                        bool& unimplemented_warned);

    // 露出のバッファと、ヒストグラムと適応の 2 つのコンピュート。ビューごとに 1 つ持ち、フレームをまたぐ。
    class ExposureState
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<ExposureState>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root);

        ~ExposureState();

        [[nodiscard]] RenderHardwareInterface::DescriptorIndex GetSrvIndex() const noexcept;
        [[nodiscard]] RenderHardwareInterface::Buffer& GetBuffer() noexcept;

        // このフレームの設定（パスの実行は後なので、ラムダに載せず持たせる）。
        void SetFrame(const ExposureSettings& new_settings, uint32_t new_width, uint32_t new_height);
        [[nodiscard]] const ExposureSettings& GetSettings() const noexcept
        {
            return this->frame_settings;
        }
        [[nodiscard]] uint32_t GetWidth() const noexcept
        {
            return this->frame_width;
        }
        [[nodiscard]] uint32_t GetHeight() const noexcept
        {
            return this->frame_height;
        }

        // 次の Exposure Prepare のパスで、バッファを作った直後と同じ 0 に戻すように頼む。シーンを切り替えたときに
        // 呼ぶ（前のシーンの明るさに合わせた露出を、次のシーンの 1 枚目に使わないため）。
        void RequestReset() noexcept;
        [[nodiscard]] bool IsResetRequested() const noexcept
        {
            return this->reset_requested;
        }
        // 頼まれていれば、バッファを 0 で埋める。頼まれていなければ何もしない。このフレームの露出を書く RecordAdapt
        // より前に呼ぶ（後に呼ぶと、Fixed と Physical Camera で、書いたばかりの露出を消す）。
        void RecordReset(RenderHardwareInterface::CommandList& commands);
        // バッファを照明が SRV で読める状態にする（フレームの最初に 1 回）。
        void RecordPrepare(RenderHardwareInterface::CommandList& commands);
        // Scene Color の輝度を 128 ビンに数える（ヒストグラムの度数をバッファに足す）。
        // background_depth_srv に値があれば、その深度が 0 の画素（カメラの背景の色で塗った画素）を数えない。
        // 深度は Scene Color と同じ大きさにする。
        void RecordHistogram(RenderHardwareInterface::CommandList& commands,
                             const RenderHardwareInterface::RootSignature& root,
                             RenderHardwareInterface::DescriptorIndex scene_color_srv, uint32_t width, uint32_t height,
                             const ExposureSettings& settings,
                             std::optional<RenderHardwareInterface::DescriptorIndex> background_depth_srv);
        // 露出を決めて、バッファに書く。ヒストグラムは 0 に戻す。
        void RecordAdapt(RenderHardwareInterface::CommandList& commands,
                         const RenderHardwareInterface::RootSignature& root, const ExposureSettings& settings);
        // バッファの全体を読み戻しに写す（テスト用）。
        void RecordCopyToReadback(RenderHardwareInterface::CommandList& commands,
                                  const RenderHardwareInterface::ReadbackBuffer& readback);
        // バッファの先頭を読み戻しの輪に写し、輪を 1 周する前（GPU が終えたフレーム）に写した現在の EV を返す。
        // まだ 1 周していなければ nullopt。
        [[nodiscard]] std::optional<float> RecordEvReadback(RenderHardwareInterface::CommandList& commands);

      private:
        ExposureState();
        void Transition(RenderHardwareInterface::CommandList& commands, RenderHardwareInterface::ResourceState after);

        std::unique_ptr<RenderHardwareInterface::Buffer> buffer;
        // 0 で埋めたアップロードのバッファ。RecordReset が buffer へ写す。
        std::unique_ptr<RenderHardwareInterface::Buffer> zero_upload;
        bool reset_requested = false;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> histogram_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> adapt_pipeline;
        ExposureSettings frame_settings;
        uint32_t frame_width = 0;
        uint32_t frame_height = 0;
        // shortcut: 輪の長さを FrameResources の最大の 3 に固定し、フェンスを見ない。1 フレームに同じビューを
        // 2 回以上描くようになったら、フェンスの値で読める写しを選ぶ。
        std::array<std::unique_ptr<RenderHardwareInterface::ReadbackBuffer>, 3> ev_readbacks;
        // 読み戻しの写し先。毎フレームの確保を避けるために使い回す。
        std::array<uint8_t, EXPOSURE_OFFSET_EV + sizeof(float)> ev_readback_bytes = {};
        uint64_t ev_readback_count = 0;
        RenderHardwareInterface::ResourceState state = RenderHardwareInterface::ResourceState::Common;
    };

    // フレームの最初に、露出のバッファを SRV の状態にするパス（照明より前）。
    // Automatic でなければ、このフレームの露出を先に書く（照明が掛ける露出と、Uber の倍率を同じフレームの値にする）。
    void AddExposurePreparePass(RenderGraph::RenderGraph& graph, ExposureState& exposure,
                                RenderHardwareInterface::DescriptorHeap& heap,
                                const RenderHardwareInterface::RootSignature& root);

    // ヒストグラム（Automatic のときだけ）と適応のパスを足す。Uber の前。
    // background_depth が有効なら、その深度が 0 の画素を数えない。背景の色を塗らないフレームは、無効のハンドルを渡す。
    void AddExposurePasses(RenderGraph::RenderGraph& graph, ExposureState& exposure,
                           RenderHardwareInterface::DescriptorHeap& heap,
                           const RenderHardwareInterface::RootSignature& root, const ExposureSettings& settings,
                           uint32_t width, uint32_t height, RenderGraph::TextureHandle scene_color,
                           RenderGraph::TextureHandle background_depth);

    // 適応のあとに現在の EV を読み戻すパス。読めたフレームだけ ev100 に書く（デバッグの表示用）。
    void AddExposureEvReadbackPass(RenderGraph::RenderGraph& graph, ExposureState& exposure, float& ev100);
}
