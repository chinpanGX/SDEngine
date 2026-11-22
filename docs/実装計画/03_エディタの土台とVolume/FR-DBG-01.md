# FR-DBG-01 Rendering Debugger の登録の仕組み

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、3.3 節の Q-DBG-01、Q-DBG-02、Q-DBG-06、3.5 節の「登録内容（動的なスキーマ）の渡し方」と「既存ファイルの変更が 0 の確かめ方」）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節、D-DBG-02、D-EDT-09、決定記録、規約から作った。通信（FR-EDT-01、FR-EDT-03）と、型情報からの自動表示（FR-INS-03）の上に作る。Display Stats（FR-DBG-02）などのパネルは、この仕組みに登録して足す。

### 受け入れ条件（仕様書のまま）

1. 登録内容から作られる ViewModel のテスト。
2. 「新しいパネルを足すときに既存ファイルの変更が 0」: テスト専用のダミーのパネルを C++ のテストの中だけに置き、自己登録の一覧に現れ、WPF の組み立てで画面の要素になることを確かめる。
3. 既存ファイルを触っていないかは、コードレビューの観点（自己登録の決まり、D-ENV-09）で見る（許可リストと `git diff` の方式は使わない）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/DebugPanel.h/.cpp` | `SDEngine::IDebugPanel` | 1 つのパネル。`Describe(DebugPanelBuilder&)` で定義（タブ名、ウィジェットの種類と並び）を書き、`WriteValues(DebugValueWriter&)` で今の値を書き、`SetWidget(widget_id, value)` と `Invoke(widget_id)` で変更を受ける |
| Core | 同上 | `SDEngine::DebugWidgetKind` | Q-DBG-01 の種類: `Enum`、`Bool`、`Int`、`Float`、`Button`、`ReadOnlyValue`、`Table`、`LineGraph`、`RenderGraphMatrix` |
| Core | 同上 | `SDEngine::DebugPanelEntry`、`SDEngine::DebugPanels` | 自己登録の一覧は、FR-EDT-11 の `SDEngine::AutoRegistry<Entry>` を使う（FR-EDT-11 の作業の計画が、デバッグパネルをこの仕組みの使い手に挙げている）。`DebugPanelEntry` は名前とパネルを作る関数。`DebugPanels` は作ったパネルを持ち、`GetRevision()` と、定義が変わったときに増やす `MarkChanged()` を持つ |
| Core | 同上 | `SDENGINE_DEBUG_PANEL(Type)` | パネルの型を、静的な初期化で一覧に登録するマクロ（D-EDT-09）。中で `SDENGINE_AUTO_REGISTER`（FR-EDT-11）を使う |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `DebugGetPanels`（qry）、`DebugPanelsChanged`、`DebugValues`（evt）、`DebugSubscribe`、`DebugSetWidget`、`DebugInvoke`（cmd） | 名前は 29 の 3.5 節と C §3 の一覧。パネルの定義と値は実行時に形が決まるので、本文の `definitions`、`values`、`DebugSetWidget` の `value` は FR-EDT-03 で足した `json` の `ftype`、パネル名の並びは `list` で持つ（仮 ID D-ENG-70）。`SDENGINE_MESSAGE`（FR-EDT-02）で登録する（FR-EDT-01、FR-RG-06 と同じ置き方） |
| Core | `Core/DebugPanelJson.cpp` | `SDEngine::WriteDebugPanelDefinitions()` | 定義を JSON（nlohmann/json。D-ENG-05）にする。ウィジェットの語彙はコンポーネントの型情報と同じ（3.5 節）。形: 型情報のフィールドと同じ `name`、`ftype`、`meta`、`visibleIf` に、Debugger 専用の `widget`（`button`、`readonly`、`table`、`lineGraph`、`renderGraphMatrix`）と、表の列（`columns`）、グラフの長さ（`length`）を足す（notes C §8.4 の形） |
| EditorLink | `Runtime/EditorLink/DebugPanelService.h/.cpp` | `DebugPanelService` | エディタとつなぐランタイム側のコードなので EditorLink に置く（D-ENG-52 の (1)。doctest からリンクできる）。FR-EDT-01 の `EditorLink` から呼ぶ。`DebugGetPanels` に定義と `revision` を返す。`revision` が変われば `DebugPanelsChanged{revision}` を送る。`DebugSubscribe` されたパネルの値だけを `DebugValues` で送る（既定 5 Hz、Stats は 10 Hz まで）。`DebugSetWidget` の `revision` が違えば `StaleRevision` を返す |
| Editor.Core | `Debugger/RenderingDebuggerViewModel.cs` | `SDEngine.Editor.Core.Debugger.RenderingDebuggerViewModel` | つないだら `DebugGetPanels` で定義を取り、`Panels`（タブ）を作る。`DebugPanelsChanged` で取り直す。見えているパネルを `DebugSubscribe` し、`DebugValues` を当てる。ウィジェットの変更を `DebugSetWidget`（`revision` 付き）で送り、`StaleRevision` なら取り直す。ランタイムが止まっている間はパネルを無効にする（U-12） |
| Editor.Core | `Debugger/DebugWidgetViewModelFactory.cs` | `DebugWidgetViewModelFactory` | enum、bool、int、float は、Inspector と同じ部品を使う。ウィジェットの定義の並びから `ComponentSchema`（FR-EDT-02）と、その値の `ComponentData`（FR-ECS-06）を作り、`InspectorViewModelBuilder.Build(ComponentSchema, data)` の `Rows` から部品（FR-INS-02 の `FieldRowViewModel` の派生の `FloatFieldViewModel` など。FR-INS-03。実装済みの `sealed` の `FieldViewModel` を包む形）を取る。`FieldViewModel` を直接作らない（コンストラクタは internal）。`Button`、`ReadOnlyValue`、`Table`、`LineGraph` はここで作る。`RenderGraphMatrix` は FR-DBG-04 で作る |
| Editor | `Debugger/RenderingDebuggerPanel.xaml(.cs)` | `RenderingDebuggerPanel` | 左にパネルの一覧、右に選んだパネルの中身（S-07）。既定の置き場所は下段のタブ（Q-DBG-06）。パネルは C# の属性で登録する（FR-EDT-11） |
| テスト | `Tests/Runtime.Tests/Core/DummyDebugPanel.cpp` | `DummyDebugPanel` | テスト専用のダミーのパネル。このファイル 1 つだけで足す（受け入れ条件 2） |

- 仕組み（`IDebugPanel`、`DebugPanels`、マクロ）は Core に置く（どの層からも参照でき、描画に依存しない。FR-EDT-11 の `AutoRegistry` も Core）。各パネルは、値の元を参照できるライブラリに置く: Display Stats（FR-DBG-02）は RenderPipeline、Render Graph のパネル（FR-DBG-04、FR-DBG-03）と Memory（FR-DBG-05）は RenderGraph、Volume のパネル（FR-DBG-06）は RenderPipeline。
- 毎フレームの値の集め方は、パネルごとに固定の大きさの入れ物にためる（D-ENG-37。エディタとつながっていなくても毎フレーム通るため、NFR-11 の対象）。JSON にするのは、送る間隔（5〜10 Hz）のときだけ。
- 通信のスレッドとメインのスレッドの受け渡しは、FR-EDT-01 の作りに従う。スレッドを足すときは `SDEngine::StartThread`（D-ENG-38）。

### 手順

1. `IDebugPanel`、`DebugPanels`、マクロを作る。ダミーのパネルが一覧に現れるテストを先に書く（下の 1）。
2. 定義の JSON を作り、ダミーのパネルの JSON を、共有のテスト用データ `Tests/Data/Debugger/debug_panel_dummy.json`（D-TST-09）と比べるテストを書く（下の 2）。共有のデータは、このテストの出力で作り、手で直さない。
3. `DebugPanelService` を作り、`DebugGetPanels`、`DebugSubscribe`、`DebugSetWidget` の往復を C++ の単体テスト（`Tests/Runtime.Tests/EditorLink/DebugPanelServiceTests.cpp`）で確かめる。
4. C# の `RenderingDebuggerViewModel` と `DebugWidgetViewModelFactory` のテストを、共有のテスト用データから書く（下の 3、4）。
5. `RenderingDebuggerPanel` を作る。`Tests\RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/Core/DummyDebugPanel.cpp（このファイルだけで足す）
namespace
{
    class DummyDebugPanel final : public SDEngine::IDebugPanel
    {
    public:
        void Describe(SDEngine::DebugPanelBuilder& builder) override
        {
            builder.SetName("Dummy");
            builder.AddFloat("exposure", {.min = 0.0f, .max = 4.0f});
            builder.AddButton("reset");
            builder.AddLineGraph("history", /*length=*/8);
        }
        // WriteValues、SetWidget、Invoke は固定の値で書く
    };
    SDENGINE_DEBUG_PANEL(DummyDebugPanel);
}

// Tests/Runtime.Tests/Core/DebugPanelRegistryTests.cpp
TEST_CASE("a debug panel added in one new file appears in the registry")       // 1
{
    const auto entries = SDEngine::AutoRegistry<SDEngine::DebugPanelEntry>::GetEntries();
    CHECK(std::ranges::any_of(entries, [](const SDEngine::DebugPanelEntry& entry) { return entry.name == "Dummy"; }));
}

TEST_CASE("the dummy panel definition matches the shared test data")           // 2
{
    CHECK(SDEngine::WriteDebugPanelDefinition("Dummy") == ReadTestDataJson("Debugger/debug_panel_dummy.json"));
}
```

```csharp
// Tests/Editor.Tests/Debugger/RenderingDebuggerViewModelTests.cs
public class RenderingDebuggerViewModelTests
{
    [Fact]   // 3（受け入れ条件 1、2 の C# 側）
    public void Panel_definitions_become_tabs_and_widgets_in_order()
    {
        var debugger = DebuggerFixture.WithDefinitions(TestData.Read("Debugger/debug_panel_dummy.json"));
        var panel = debugger.Panels.Single(tab => tab.Name == "Dummy");
        Assert.Collection(panel.Widgets,
            widget => Assert.IsType<FloatFieldViewModel>(widget),   // InspectorViewModelBuilder.Build の Rows から取った部品
            widget => Assert.IsType<ButtonWidgetViewModel>(widget),
            widget => Assert.Equal(8, Assert.IsType<LineGraphWidgetViewModel>(widget).Length));
    }

    [Fact]   // 4
    public void Stale_revision_makes_the_editor_fetch_the_definitions_again() { }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 登録内容から作られる ViewModel | `RenderingDebuggerViewModelTests` | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. ダミーのパネルが一覧に現れ、画面の要素になる | `DebugPanelRegistryTests`（doctest）と、同じ共有データからの `RenderingDebuggerViewModelTests` の 3 | `Build/test-log.txt` |
| 3. 既存ファイルを触っていない | レビューで見る（自己登録の決まり。D-ENV-09）。ダミーのパネルの追加が 1 ファイルだけであること | レビューの記録 |

### 実装で確かめること

- 静的ライブラリの中の自己登録が、リンクで消えないか（MSVC は参照されない `.obj` を静的ライブラリから取り込まない）。消えるなら、FR-ECS-03 と同じ対策（`/WHOLEARCHIVE` か、登録用のシンボルの参照）を使う。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 登録の仕組み（`IDebugPanel`、`DebugPanels`、マクロ）は Core に置く。各パネルは、値の元があるライブラリに置く（Display Stats は Runtime.exe の値を使うが、テストできるように RenderPipeline に置く）。ランタイム側の受け口 `DebugPanelService` は EditorLink に置く（D-ENG-52）。
2. C++ と C# で共有するテスト用データは `Tests/Data/<機能>/`（ここは `Tests/Data/Debugger/`。D-TST-09 と同じ）。
3. ウィジェットの定義の JSON は、型情報のフィールドと同じ `name`、`ftype`、`meta`、`visibleIf` に、Debugger 専用の `widget`（`button`、`readonly`、`table`、`lineGraph`、`renderGraphMatrix`）と、表の列、グラフの長さを足す形（notes C §8.4 の形）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. メッセージの本文の定義と値は、FR-EDT-03 で型情報に足した `json`（と `list`）で運ぶ（仮 ID D-ENG-70）。それまでの型情報では、入れ子と並びを持てなかった。
2. enum、bool、int、float のウィジェットは、定義から `ComponentSchema` と `ComponentData` を作り、`InspectorViewModelBuilder.Build(ComponentSchema, data)` の `Rows` から取る（FR-INS-03 の形。実装済みの `FieldViewModel` は `sealed` でコンストラクタが internal のため）。
