#pragma once

#include <ctime>
#include <filesystem>
#include <optional>
#include <string>

namespace SDEngine::RenderHardwareInterface
{
    struct PixCaptureResult
    {
        bool ok = false;
        std::filesystem::path path;
        // ok が false のときの理由（日本語）。
        std::string error;
    };

    // PIX の GPU キャプチャ（FR-DBG-08）。キャプチャ用の DLL（WinPixGpuCapturer.dll）は、D3D12 のデバイスを作る
    // 前に読み込む必要がある（--pix のときだけ。D-EDT-16）。PIX のマーカー（GpuMarkers）とは別で、マーカーは常に出す。
    // メインスレッドだけで使う。
    class PixCapture
    {
      public:
        // PIX のインストール先（pix_root。無ければ環境変数 SDENGINE_PIX_ROOT、それも無ければ %ProgramFiles%\Microsoft
        // PIX）の、一番新しい版のフォルダから WinPixGpuCapturer.dll を探す。無ければ nullopt（PIX が無い環境）。
        [[nodiscard]] static std::optional<std::filesystem::path> FindCapturerPath(
            std::optional<std::filesystem::path> pix_root = std::nullopt);

        // directory の下の <日時>.wpix。日時は local_time の yyyyMMdd-HHmmss で、同じ名前があれば -2、-3
        // を足す（D-ENG-52）。
        [[nodiscard]] static std::filesystem::path MakeCaptureFileName(const std::filesystem::path& directory,
                                                                       const std::tm& local_time);

        // 今のローカル時刻での MakeCaptureFileName。
        [[nodiscard]] static std::filesystem::path MakeCaptureFileName(const std::filesystem::path& directory);

        // DLL を探して読み込む。D3D12 のデバイスを作る前に呼ぶ。読み込めたら true（IsAvailable と同じ）。
        // 見つからない、読み込めないときは false で、以後の RequestCapture は何もしない。
        bool LoadCapturer(std::optional<std::filesystem::path> pix_root = std::nullopt);

        [[nodiscard]] bool IsAvailable() const noexcept;

        // 次のフレームのキャプチャを path に書く依頼。使えないとき、前の依頼が終わっていないときは false。
        bool RequestCapture(std::filesystem::path path);

        // 依頼があれば、フレームのコマンドを記録する前にキャプチャを始める。
        void OnFrameBegin();

        // キャプチャ中なら、フレームのコマンドを出したあとに終えてファイルに書く。
        void OnFrameEnd();

        // 終わった（または始められなかった）キャプチャの結果を 1 回だけ返す。
        [[nodiscard]] std::optional<PixCaptureResult> TakeResult();

      private:
        bool available = false;
        std::optional<std::filesystem::path> requested_path;
        std::optional<std::filesystem::path> capturing_path;
        std::optional<PixCaptureResult> result;
    };
}
