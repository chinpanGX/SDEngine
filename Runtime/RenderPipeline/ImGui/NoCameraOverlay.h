#pragma once

namespace SDEngine::RenderPipeline
{
    // Game View にメインカメラ（Tag が MainCamera のカメラ）が無いときの表示（FR-GV-01）。画面の中央に 1 行の文字を出す。
    // ImGui のフレームの中（ImGuiRenderer::BeginFrame と Render のあいだ）で呼ぶ。
    // 既定のフォントは日本語の字形を持たないので、文字は ASCII にする。
    class NoCameraOverlay
    {
      public:
        // 窓に出す文字。
        [[nodiscard]] static const char* GetMessage() noexcept;

        // 窓を出す。width と height は、描き先の大きさ（画素）。
        static void Draw(uint32_t width, uint32_t height);
    };
}
