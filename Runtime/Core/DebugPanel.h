#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/AutoRegistry.h"

namespace SDEngine
{
    // Rendering Debugger のウィジェットの種類。
    enum class DebugWidgetKind : uint8_t
    {
        Enum,
        Bool,
        Int,
        Float,
        Button,
        ReadOnlyValue,
        Table,
        LineGraph,
        RenderGraphMatrix,
    };

    // 定義の JSON に書く widget の名前（enum、bool、int、float は型情報と同じ ftype で表すので、widget は書かない）。
    [[nodiscard]] std::string_view ToString(DebugWidgetKind kind);

    // 型情報の meta と同じ語彙。書かなかった項目は定義に出さない。
    struct DebugWidgetMeta
    {
        std::optional<float> min;
        std::optional<float> max;
        std::optional<float> step;
        std::string unit;
        std::string tooltip;
        // 条件付き表示（型情報の visibleIf と同じ形の JSON）。
        std::optional<nlohmann::json> visible_if;
    };

    struct DebugTableColumn
    {
        std::string name;
        // 型情報の ftype（"float"、"int"、"string" など）。
        std::string ftype;
    };

    // ウィジェット 1 つの定義。name がパネルの中の widget_id になる。
    struct DebugWidgetDefinition
    {
        std::string name;
        DebugWidgetKind kind = DebugWidgetKind::ReadOnlyValue;
        // Bool、Int、Float、Enum は固定。ReadOnlyValue は表示する値の型。それ以外は空。
        std::string ftype;
        // Enum だけ。
        std::string enum_name;
        std::vector<std::string> enum_values;
        // 項目ごとの ID（--debug-widget と SetWidget の値）。表示名だけの Enum では空。enum_values と同じ並び。
        std::vector<std::string> enum_ids;
        DebugWidgetMeta meta;
        // Table だけ。
        std::vector<DebugTableColumn> columns;
        // LineGraph だけ。点の数。
        uint32_t length = 0;
    };

    struct DebugPanelDefinition
    {
        std::string name;
        std::vector<DebugWidgetDefinition> widgets;
    };

    // IDebugPanel::Describe が、パネルの定義を書く入れ物。同じ widget_id を 2 回足すのはバグとして止める。
    class DebugPanelBuilder
    {
      public:
        void SetName(std::string_view name);

        void AddEnum(std::string_view widget_id, std::string_view enum_name, std::span<const std::string_view> values,
                     DebugWidgetMeta meta = {});
        // 項目ごとに ID と表示名の組を持つ Enum。ids と labels は同じ長さ。
        void AddEnum(std::string_view widget_id, std::string_view enum_name, std::span<const std::string_view> ids,
                     std::span<const std::string_view> labels, DebugWidgetMeta meta = {});
        void AddBool(std::string_view widget_id, DebugWidgetMeta meta = {});
        void AddInt(std::string_view widget_id, DebugWidgetMeta meta = {});
        void AddFloat(std::string_view widget_id, DebugWidgetMeta meta = {});
        void AddButton(std::string_view widget_id, DebugWidgetMeta meta = {});
        void AddReadOnlyValue(std::string_view widget_id, std::string_view ftype, DebugWidgetMeta meta = {});
        void AddTable(std::string_view widget_id, std::vector<DebugTableColumn> columns, DebugWidgetMeta meta = {});
        void AddLineGraph(std::string_view widget_id, uint32_t length, DebugWidgetMeta meta = {});
        void AddRenderGraphMatrix(std::string_view widget_id, DebugWidgetMeta meta = {});

        [[nodiscard]] const DebugPanelDefinition& GetDefinition() const;

      private:
        DebugWidgetDefinition& Add(std::string_view widget_id, DebugWidgetKind kind, DebugWidgetMeta meta);

        DebugPanelDefinition definition;
    };

    // IDebugPanel::WriteValues が、今の値を書く入れ物。送る間隔（5〜10 Hz）のときだけ呼ばれるので、JSON を作ってよい。
    // 書かなかったウィジェットは、値を送らない（エディタは前の値のまま）。
    class DebugValueWriter
    {
      public:
        void Set(std::string_view widget_id, nlohmann::json value);
        // LineGraph の値（古い点から順に）。
        void SetLineGraph(std::string_view widget_id, std::span<const float> points);

        [[nodiscard]] const nlohmann::json& GetValues() const;

      private:
        nlohmann::json values = nlohmann::json::object();
    };

    // デバッグパネル 1 つ。パネルは SDENGINE_DEBUG_PANEL で 1 ファイルだけで足せる。
    // 呼ぶのはメインスレッドだけ。
    class IDebugPanel
    {
      public:
        virtual ~IDebugPanel() = default;

        // タブ名とウィジェットの定義を書く。定義が変わったときは DebugPanels::MarkChanged を呼ぶと、また呼ばれる。
        virtual void Describe(DebugPanelBuilder& builder) = 0;

        virtual void WriteValues(DebugValueWriter& writer) = 0;

        // エディタからの変更。受け取れたら true（widget_id が無い、値の型が違うときは false）。
        virtual bool SetWidget(std::string_view widget_id, const nlohmann::json& value)
        {
            static_cast<void>(widget_id);
            static_cast<void>(value);
            return false;
        }

        // ボタンが押された。受け取れたら true。
        virtual bool Invoke(std::string_view widget_id)
        {
            static_cast<void>(widget_id);
            return false;
        }
    };

    // 自己登録の 1 件。name はパネルの名前（Describe の SetName と同じ）。
    struct DebugPanelEntry
    {
        std::string name;
        std::function<std::unique_ptr<IDebugPanel>()> create;
    };

    // 登録の 1 件を作る（SDENGINE_DEBUG_PANEL が使う）。名前は、作ったパネルの Describe から取る。
    template <typename Panel> [[nodiscard]] DebugPanelEntry MakeDebugPanelEntry()
    {
        DebugPanelBuilder builder;
        Panel().Describe(builder);
        return DebugPanelEntry{.name = builder.GetDefinition().name,
                               .create = [] { return std::unique_ptr<IDebugPanel>(std::make_unique<Panel>()); }};
    }

    // 作ったパネルを持つ。パネルの順は名前の順。定義の版（revision）は、定義が変わるたびに増える。
    class DebugPanels
    {
      public:
        // 自己登録の一覧（AutoRegistry<DebugPanelEntry>）のパネルを作る。
        DebugPanels();
        explicit DebugPanels(std::span<const DebugPanelEntry> entries);

        // 1 から始まり、MarkChanged のたびに増える。エディタとの定義の食い違いの検出に使う（StaleRevision）。
        [[nodiscard]] int32_t GetRevision() const;

        // 定義が変わった。revision を増やし、次の GetDefinitions で Describe を呼び直す。
        void MarkChanged();

        // 値の版。ApplyDebugSetWidget / ApplyDebugInvoke が受け取るたびに増える。ゲーム画面のオーバーレイが、
        // エディタとオーバーレイのどちらで変えた値も読み直す合図に使う。
        [[nodiscard]] uint32_t GetValueRevision() const;
        void MarkValuesChanged();

        [[nodiscard]] uint32_t GetPanelCount() const;

        // 無ければ nullptr。"<パネル名>@<購読の ID>" は、購読ごとに別の選択を持つ、同じ型の別のインスタンス
        // （初めて引いたときに作る。定義の一覧には入らない）。
        [[nodiscard]] IDebugPanel* Find(std::string_view name);

        // 名前の順。定義が変わっていれば、Describe を呼び直してから返す。
        [[nodiscard]] std::span<const DebugPanelDefinition> GetDefinitions();

      private:
        struct Slot
        {
            std::unique_ptr<IDebugPanel> panel;
            DebugPanelDefinition definition;
            std::function<std::unique_ptr<IDebugPanel>()> create;
        };

        void Describe();
        [[nodiscard]] IDebugPanel* FindInstance(std::string_view name);

        std::vector<Slot> slots;
        // 購読ごとのインスタンス。definition.name は "<パネル名>@<購読の ID>"。
        std::vector<Slot> instances;
        std::atomic<int32_t> revision{1};
        uint32_t value_revision = 0;
        bool dirty = true;
        std::vector<DebugPanelDefinition> definitions;
    };

    // 1 つのパネルの定義を JSON にする。形: {"name", "widgets": [{"name", "ftype", "meta", "visibleIf", "widget",
    // "enum", "enumValues", "enumIds", "columns", "length"}]}（型情報のフィールドと同じ name、ftype、meta、visibleIf
    // に、 Debugger 専用の widget、columns、length を足す）。
    [[nodiscard]] nlohmann::json WriteDebugPanelDefinition(const DebugPanelDefinition& definition);

    // 自己登録の一覧にある名前のパネルの定義。無ければ null。
    [[nodiscard]] nlohmann::json WriteDebugPanelDefinition(std::string_view name);

    // 全パネルの定義の配列（名前の順。DebugGetPanels の応答の definitions）。
    [[nodiscard]] nlohmann::json WriteDebugPanelDefinitions(DebugPanels& panels);

    // 値の変更とボタンを、名前のパネルへ渡す。エディタ（DebugPanelService）とゲーム画面のオーバーレイ
    // が同じ経路で登録の値を変える。パネルが無い、受け取れないときは false。
    bool ApplyDebugSetWidget(DebugPanels& panels, std::string_view panel_name, std::string_view widget_id,
                             const nlohmann::json& value);
    bool ApplyDebugInvoke(DebugPanels& panels, std::string_view panel_name, std::string_view widget_id);
}

// パネルの型を、静的な初期化で一覧に登録する。.cpp のファイルの先頭の階層（無名の名前空間の中でもよい）に、
// 型ごとに 1 回書く。パネルの名前は、Describe の SetName で決める。
//   SDENGINE_DEBUG_PANEL(DisplayStatsPanel);
// 静的ライブラリの中のパネルは、リンクで消えないよう /WHOLEARCHIVE で残す（SDENGINE_AUTO_REGISTER と同じ）。
#define SDENGINE_DEBUG_PANEL(Type)                                                                                     \
    SDENGINE_AUTO_REGISTER(::SDEngine::DebugPanelEntry, Type, (::SDEngine::MakeDebugPanelEntry<Type>()))
