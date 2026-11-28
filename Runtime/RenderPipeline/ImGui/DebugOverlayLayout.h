#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"

namespace SDEngine::RenderPipeline
{
    // ゲーム画面のオーバーレイ（FR-DBG-12）の要素 1 つ。登録のウィジェット 1 つに対応する。
    // ImGui に渡す文字列は、作るときに作っておく（毎フレーム確保しない。NFR-11）。
    struct DebugOverlayElement
    {
        std::string panel;
        std::string name;
        DebugWidgetKind kind = DebugWidgetKind::ReadOnlyValue;
        // ImGui のラベル（"name##panel/name"）。表示は name で、ID はパネルをまたいで重ならない。
        std::string label;
        // Enum の表示名を '\0' で区切り、最後に '\0' を足した文字列（ImGui::Combo の items_separated_by_zeros）。
        std::string enum_items;
        // Enum の値として SetWidget に渡す文字列（enum_ids があればそれ、無ければ表示名）。
        std::vector<std::string> enum_values;
        DebugWidgetMeta meta;
        std::vector<DebugTableColumn> columns;
        uint32_t length = 0;
    };

    struct DebugOverlayPanel
    {
        std::string name;
        std::vector<DebugOverlayElement> elements;
    };

    struct DebugOverlayLayout
    {
        // 作ったときの定義の版。0 は未作成。
        int32_t revision = 0;
        std::vector<DebugOverlayPanel> panels;
    };

    // 登録の定義（名前の順）から要素の一覧を作る。ImGui は呼ばない。
    [[nodiscard]] DebugOverlayLayout BuildDebugOverlayLayout(std::span<const DebugPanelDefinition> definitions,
                                                             int32_t revision);

    // panels の版が layout と違うときだけ作り直す。作り直したら true。
    bool UpdateDebugOverlayLayout(DebugOverlayLayout& layout, DebugPanels& panels);

    // --dump-debug-overlay の overlayElements（[{"panel", "name", "kind"}]。kind は ToString(DebugWidgetKind)）。
    [[nodiscard]] nlohmann::json WriteDebugOverlayElements(const DebugOverlayLayout& layout);
}
