#pragma once

#include <cstdint>

#include "Core/Guid.h"
#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    class Scene;

    // 押せる部品（Button、Toggle、Slider、Scrollbar、Input
    // Field）に共通の項目。部品の型の基底にする。単独では登録しない。
    // 保存は構造体の入れ子に対応していないので、部品の型のフィールドとして 1 段に並べる。
    struct SelectableSettings
    {
        bool enabled = true;
        // 偽なら押せない。色は disabled_color になる。
        bool interactable = true;
        // 色を掛ける相手。Image も Text も持たなければ、色は変わらない（押す判定は動く）。
        EntityRef target_graphic;
        // リニア。Target Graphic の色に掛ける。既定は、Unity の既定の色をリニアに直した値。
        Color normal_color{1.0f, 1.0f, 1.0f, 1.0f};
        Color highlighted_color{0.913099f, 0.913099f, 0.913099f, 1.0f};
        Color pressed_color{0.577580f, 0.577580f, 0.577580f, 1.0f};
        Color disabled_color{0.577580f, 0.577580f, 0.577580f, 0.501961f};
        // 秒。0 以下なら、すぐに変える。
        float fade_duration = 0.1f;
    };

    // 部品のコンポーネントを探す。enabled が偽のものは飛ばす。無ければ nullptr。
    // 返すポインタの寿命は、Entity::Read の参照と同じ。
    [[nodiscard]] const SelectableSettings* FindSelectable(Entity entity);
    // entity から親へたどり、最初の部品を返す。無ければ空の Guid。
    [[nodiscard]] Guid FindSelectableAncestor(Scene& scene, const Guid& entity);

    // 部品のシステムから見た、再生の状態。
    enum class UiPlayMode : uint8_t
    {
        Stopped,
        Paused,
        Playing,
    };

    // 入力が渡されないフレームは、is_playing が真でも Stopped にする。
    // 入力の無い撮影で、補間の途中の色を写さないため。コマ送りの 1 フレームは Playing。
    [[nodiscard]] UiPlayMode GetUiPlayMode(const SystemContext& context);
}

// 部品に共通の項目のフィールド。部品の型の SDENGINE_COMPONENT の引数の先頭に書く。
#define SDENGINE_SELECTABLE_FIELDS                                                                                     \
    SDENGINE_FIELD(enabled), SDENGINE_FIELD(interactable), SDENGINE_FIELD(target_graphic),                             \
        SDENGINE_FIELD(normal_color, .show_alpha = true), SDENGINE_FIELD(highlighted_color, .show_alpha = true),       \
        SDENGINE_FIELD(pressed_color, .show_alpha = true), SDENGINE_FIELD(disabled_color, .show_alpha = true),         \
        SDENGINE_FIELD(fade_duration, .min = 0.0f)
