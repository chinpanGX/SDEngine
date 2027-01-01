#pragma once

#include <filesystem>
#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine
{
    class FrameStats;
}

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    class ColliderGizmoRenderer;
    class GridRenderer;
    class IconRenderer;
    class ImGuiRenderer;
    class SelectionOutlinePass;
    class EditorMeshRenderer;
    class TextureUploader;
    class VolumeGizmoRenderer;

    // ビューポート内の ImGui のフレームに、外（EditorLink のギズモ）が足す窓口。RenderPipeline は EditorLink
    // を 参照しないので、この窓口を通す。メインスレッド（コマンドを記録するスレッド）から呼ばれる。
    class IImGuiClient
    {
      public:
        virtual ~IImGuiClient() = default;

        // ImGui のフレームを始める直前。ビューポートの ImGui
        // のコンテキストが現在になっている。入力（マウスの位置とボタン）を ImGui の io に渡す。
        virtual void BeforeFrame(uint32_t width, uint32_t height) = 0;

        // ImGui のフレームの中（アイコンのあと、Stats のあと）。ImGuizmo などを描く。
        virtual void Draw(const RenderScene& scene, uint32_t width, uint32_t height) = 0;
    };

    // エディタのビューポートに足す表示の指定。
    struct EditorOverlayOptions
    {
        // グリッドとアイコンの表示の切り替えは、Gizmos メニューが足す。いまは常に描く。
        bool draw_grid = true;
        bool draw_icons = true;
        bool draw_selection_outline = true;
        // Local Volume のギズモ。Gizmos メニューの Volume の項目（ViewOptions::show_volume）。
        bool draw_volumes = true;
        // 選んだ Collider の線。
        bool draw_colliders = true;
        // 選んだ Audio Source の Min Distance と Max Distance の球の線。
        bool draw_audio_ranges = true;
        // 選んだ Particle System の、粒の出る形の線。
        bool draw_particle_shapes = true;
        // Stats（FPS、CPU / GPU 時間）の元。null なら Stats は描かない（画像テストは、毎回変わる値を描かない）。
        const FrameStats* stats = nullptr;
        // ImGui のフレームに足すもの（ギズモ）。null なら足さない。
        IImGuiClient* imgui_client = nullptr;
        // true なら画面の中央に「メインカメラが無い」表示を出す（Game View）。
        bool draw_no_camera = false;
    };

    // ビューポート内の表示（Editor Overlay と
    // ImGui）。エディタで表示しているときだけ、 シーンを描いたあとに足す。
    //   RenderOverlay: グリッド → Volume のギズモ → Collider の線 → 音の範囲の線 → 粒の出る形の線
    //                  → 選択アウトライン（描く先へ直接）。
    //   RenderImGui:   アイコン → Stats（Dear ImGui。ビューポートの Back Buffer へ）。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames、textures より先に壊す。
    class EditorOverlay
    {
      public:
        // font_path は、アイコンのフォント（既定は exe の隣の Fonts/MaterialSymbolsOutlined.ttf）。
        // textures の Collect は、呼び出し側が毎フレーム呼ぶ。
        [[nodiscard]] static Result<std::unique_ptr<EditorOverlay>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, TextureUploader& textures,
            RenderHardwareInterface::Format color_format);
        [[nodiscard]] static Result<std::unique_ptr<EditorOverlay>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, TextureUploader& textures,
            RenderHardwareInterface::Format color_format, const std::filesystem::path& icon_font_path);

        ~EditorOverlay();
        EditorOverlay(const EditorOverlay&) = delete;
        EditorOverlay& operator=(const EditorOverlay&) = delete;

        // Editor Overlay のパス。depth は、シーンを描いた深度（target と同じ大きさ）。mesh_renderer
        // は、選択マスクを描くのに使う。
        void RenderOverlay(const RenderScene& scene, std::span<const GpuModel> models,
                           EditorMeshRenderer& mesh_renderer, RenderHardwareInterface::Texture& target,
                           RenderHardwareInterface::Texture& depth, const EditorOverlayOptions& options);

        // ImGui（ビューポート内）のパス。
        void RenderImGui(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                         const EditorOverlayOptions& options);

        [[nodiscard]] GridRenderer& GetGrid() noexcept
        {
            return *this->grid;
        }
        [[nodiscard]] SelectionOutlinePass& GetSelectionOutline() noexcept
        {
            return *this->outline;
        }
        [[nodiscard]] VolumeGizmoRenderer& GetVolumeGizmo() noexcept
        {
            return *this->volume_gizmo;
        }
        [[nodiscard]] ColliderGizmoRenderer& GetColliderGizmo() noexcept
        {
            return *this->collider_gizmo;
        }
        [[nodiscard]] IconRenderer& GetIcons() noexcept
        {
            return *this->icons;
        }
        [[nodiscard]] ImGuiRenderer& GetImGui() noexcept
        {
            return *this->imgui;
        }

      private:
        EditorOverlay();

        // 宣言の逆順に壊す。ImGuiRenderer が最後（IconRenderer が参照するので、IconRenderer がさき）。
        std::unique_ptr<ImGuiRenderer> imgui;
        std::unique_ptr<IconRenderer> icons;
        std::unique_ptr<GridRenderer> grid;
        std::unique_ptr<SelectionOutlinePass> outline;
        std::unique_ptr<VolumeGizmoRenderer> volume_gizmo;
        std::unique_ptr<ColliderGizmoRenderer> collider_gizmo;
    };
}
