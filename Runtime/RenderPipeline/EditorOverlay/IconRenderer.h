#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

#include "RenderPipeline/RenderScene.h"

struct ImFont;

namespace SDEngine::RenderPipeline
{
    class ImGuiRenderer;

    enum class OverlayIconKind : int32_t
    {
        Light,
        Camera,
        Volume,
        AudioSource,
        AudioListener,
    };

    // ライト、カメラ、Volume、Audio Source、Audio Listener のアイコン（Editor Overlay
    // の一部）。字形は、エディタと同じアイコンセット （Material Symbols Outlined）のフォントから作り、ImGui
    // のフォントの atlas のテクスチャとして GPU に載せる。 画面上で一定の大きさ（ICON_SIZE
    // 画素）で、ワールドの位置の画面上の点に描く。ImGui のフレームの中 （ImGuiRenderer::BeginFrame と Render
    // のあいだ）で Draw を呼ぶ。
    class IconRenderer
    {
      public:
        // アイコンの大きさ（画素）。カメラからの距離によらず一定。
        static constexpr float ICON_SIZE = 20.0f;

        // font_path の TTF を ImGui に足す。読めなければ、フォントなしで作る（Draw
        // は、字形の代わりに小さな四角を描く）。
        explicit IconRenderer(ImGuiRenderer& imgui, const std::filesystem::path& font_path);

        // Material Symbols の字形（UTF-8）。
        [[nodiscard]] static std::string_view GetGlyph(OverlayIconKind kind) noexcept;
        // その字形のコードポイント。
        [[nodiscard]] static uint32_t GetCodepoint(OverlayIconKind kind) noexcept;

        // アイコンのフォントを読めたか。
        [[nodiscard]] bool HasFont() const noexcept
        {
            return this->font != nullptr;
        }
        // フォントが、その種類の字形を持っているか。
        [[nodiscard]] bool HasGlyph(OverlayIconKind kind) const;

        // scene のライト、カメラ、Volume、音の部品を、width x height の画面に描く（ImGui
        // の背景の描画リストへ）。カメラが無い ときは何も描かない。視点の後ろの点は描かない。描いた数を返す。
        uint32_t Draw(const RenderScene& scene, uint32_t width, uint32_t height) const;

        // ワールドの位置を、画面の画素の位置（左上が原点）にする。視点の後ろ（または近づきすぎ）なら false。
        [[nodiscard]] static bool ProjectToScreen(const RenderScene& scene, const Float3& world, uint32_t width,
                                                  uint32_t height, float& screen_x, float& screen_y);

      private:
        ImGuiRenderer& imgui;
        ImFont* font = nullptr;
    };

    // exe の隣の Fonts/MaterialSymbolsOutlined.ttf（ビルドが Editor/Editor/Fonts/ からコピーする）。
    [[nodiscard]] std::filesystem::path GetIconFontPath();
}
