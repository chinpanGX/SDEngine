#pragma once

namespace SDEngine::App
{
    // 単体の窓に描くもの。
    enum class FrameContent
    {
        Scene,
        // 背景の色でクリアするだけ。
        Black,
        Triangle
    };

    struct FrameContentInput
    {
        bool is_player = false;
        bool has_editor = false;
        // glTF の表示でなく、scene_view がある。
        bool can_draw_scene = false;
        bool has_camera = false;
        bool has_meshes = false;
    };

    // GPU を使わずに決める（単体テストで確かめるため、記録の処理から分けてある）。
    [[nodiscard]] FrameContent ChooseFrameContent(const FrameContentInput& input);
} // namespace SDEngine::App
