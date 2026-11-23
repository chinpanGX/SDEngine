# FR-DBG-09 トゥーン用デバッグパネル

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」の表）、D-DBG-02（パネルを C++ から登録する）、D-DBG-03（元のデータを出す機能のあとに作る）、D-TOON-08、§3.5（登録内容の渡し方）、D-ENG-52（シェーダの置き場所）、D-ENV-09（既存ファイルを変えずに足す）から作った。名前は「Rendering Debugger の登録の仕組み」（FR-DBG-01）と「Material / Lighting のデバッグ表示」（FR-DBG-07。06）、「描画モード切替とデバッグ表示」（FR-SV-08。06）の作業の計画に合わせた（パネルは `RenderPipeline/Debug/` に置く）。

### 受け入れ条件（仕様書のまま）

表示ごとの画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/ToonDebugPanel.cpp` | `SDEngine::RenderPipeline::ToonDebugPanel` | Toon パネルを自己登録する（`SDENGINE_DEBUG_PANEL`。FR-DBG-01 の `IDebugPanel`。既存ファイルを変えない）。`Describe()` で、ID が `view`、表示名が「Toon View」の `Enum` のウィジェット（下の 7 つ。項目ごとに ID と表示名の組）を 1 つ書き、`SetWidget()` で `ToonDebugSettings` を書き換える（ID と値の書き方は決めたこと 3） |
| RenderPipeline | `RenderPipeline/Toon/ToonDebugView.h` | `SDEngine::RenderPipeline::ToonDebugViewMode`、`ToonDebugSettings` | トゥーンの表示の種類の `enum class`: `Off` と、`Shading`（Lit と Shade の混ぜ具合。Shading Shift / Shading Toony を掛けたあとの係数）、`Shadow`（影の受け）、`GiEqualization`（環境光）、`Rim`（MatCap と Parametric Rim）、`Emission`、`OutlineOnly` の 6 つ（決めたことの 1）。表示名は `VRMC_materials_mtoon` 1.0 の式の項にそろえる（Off、Shading、Shadow、GI Equalization、Rim、Emission、Outline Only）。`--debug-widget` とマニフェストで使う値の ID は snake_case（`off`、`shading`、`shadow`、`gi_equalization`、`rim`、`emission`、`outline_only`。決めたこと 3）。`ToonDebugSettings` は今の値を持つ |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.cpp`、`ToonOutlinePass.cpp`（足す） | — | 選んだ表示の種類を、シェーダのルート定数で渡す。`OutlineOnly` では、トゥーンの本体（パス 9 と、パス 13 の BLEND の MToon）を描かず、アウトラインだけを描く |
| 共通ヘッダ | `Runtime/Shaders/MToonShading.h`（FR-TOON-02。足す） | `MToonDebugTerm()` | 表示の種類ごとに、式の途中の値を返す。`Shading` と `Shadow` と `GiEqualization` は係数を灰色で、`Rim` と `Emission` はその項の色を返す（露出とトーンマップを通さない。FR-SV-08 のデバッグ表示と同じ扱い） |
| シェーダ | `Runtime/Shaders/MToon.hlsl`（足す） | — | 表示の種類が `Off` でなければ、`MToonDebugTerm()` の値を出力する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ToonDebugPanelTests.cpp` | — | 下のテストコード 1、2 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/MToonShadingTests.cpp`（FR-TOON-02。足す） | — | 下のテストコード 3 |

- WPF の画面は、登録内容から自動で組み立てる（D-DBG-02）ので、Editor の画面のファイルは足さない。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- `ToonDebugSettings` は、Material / Lighting のデバッグ表示の `DebugViewSettings`（FR-SV-08、FR-DBG-07）とは別に持つ（Q-DBG-04 の「Scene View の Debug と設定を共有する」は Material / Lighting の要件のもので、この要件の受け入れ条件には無い）。

### 手順

1. `ToonDebugViewMode` と `ToonDebugPanel` を作り、テスト 1、2 を先に書いて失敗を確かめてから通す。
2. `MToonDebugTerm()` とテスト 3 を作って通す。
3. `ToonForwardPass`、`ToonOutlinePass`、`MToon.hlsl` に表示の種類を足す。
4. 6 つの表示の画像を描き、候補を作る（承認待ち。描き分け方は決めたこと 2、3）。
5. `Off` のときの `test_toon_upper_body` の候補との差が 0 であることを確かめる（D-TST-12 の (1)）。
6. `RunTests.bat` を回す。

### テストコード

```cpp
// RenderPipeline/ToonDebugPanelTests.cpp（L1）
TEST_CASE("the Toon panel is registered and lists the seven view modes")
{
    const auto entries = SDEngine::AutoRegistry<SDEngine::DebugPanelEntry>::GetEntries();
    CHECK(std::ranges::any_of(entries, [](const auto& entry) { return entry.name == "Toon"; }));
    const auto definition = SDEngine::WriteDebugPanelDefinition("Toon");  // FR-DBG-01 の JSON
    CHECK(EnumLabels(definition, "view") ==   // 表示名
          std::vector<std::string>{"Off", "Shading", "Shadow", "GI Equalization", "Rim", "Emission", "Outline Only"});
    CHECK(EnumIds(definition, "view") ==      // --debug-widget の値（決めたこと 3）
          std::vector<std::string>{"off", "shading", "shadow", "gi_equalization", "rim", "emission", "outline_only"});
}

TEST_CASE("changing the widget sets the toon view mode")
{
    // SetWidget("view", "outline_only") のあと、ToonDebugSettings の値が OutlineOnly
}

// RenderPipeline/MToonShadingTests.cpp（L1。足す）
TEST_CASE("each debug term equals the matching intermediate value of the reference")
{
    // MakeCases() の入力で、MToonDebugTerm(Shading) が MToonReference の陰影の係数と 1e-5 以内、ほかの項も同じ
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 表示ごとの画像テスト | Off 以外の 6 つの表示の種類ごとに、ヘッドレス実行（FR-TST-01）で `test_toon_upper_body` を描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。表示の種類は `--debug-widget Toon/view=<値の ID>` で選び、マニフェストの項目 `test_toon_debug_<値の ID>`（例: `test_toon_debug_gi_equalization`）の `scene` と `args` に書く（決めたこと 2、3） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| （補助）登録とウィジェット | `ToonDebugPanelTests.cpp`（L1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行 |
| （補助）表示の値 | `MToonShadingTests.cpp` のテスト 3（L1） | 同上 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- MToon のシェーディング（FR-TOON-02）、トゥーンのアウトライン（FR-TOON-04）（§4 の表）
- 描画モード切替とデバッグ表示（FR-SV-08。デバッグ表示は露出とトーンマップを通さない扱い）

### 実装で確かめること

- `OutlineOnly` で本体を描かないとき、アウトラインの裏面の描画が本体の深度（Depth Prepass）で隠れる所が残ること（Depth Prepass はトゥーンの物体を入れたまま）。本体の形が黒く抜けて見えるなら、そのまま記録し、Depth Prepass から外すかは報告する。
- 表示の値を露出とトーンマップを通さずに出す経路が、FR-SV-08 の `DebugViewPass` と同じ扱いになること（Toon は Forward で描くので、`DebugViewPass` ではなく `ToonForwardPass` で出す）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 表示の種類は、Off のほかに、Lit と Shade の混ぜ具合（Shading Shift / Shading Toony を掛けたあとの係数）、影の受け、GI Equalization の環境光、Rim（MatCap と Parametric Rim）、Emission、アウトラインだけ、の 6 つにし、MToon の式の項の名前（`VRMC_materials_mtoon` 1.0）にそろえる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

2. 自己解決（D-PH-31）: デバッグパネルのウィジェットに起動時に値を入れる汎用の引数 `--debug-widget <パネル>/<ウィジェット>=<値>`（何回でも付けられる）を足す。中では、エディタからの `DebugSetWidget` と同じ関数を呼ぶ（経路を 2 つにしない）。6 つの表示の画像は、マニフェストの項目 `test_toon_debug_<表示の名前>` に `"scene": "test_toon_upper_body"` と `"args": ["--debug-widget", "Toon/View=<表示の名前>"]` を書いて描く（FR-ANIM-02 の決めたこと 3、FR-TOON-02 の決めたこと 4）。パネルとウィジェットの名前は Rendering Debugger に出す名前と同じにし、作るときに引数の名前と一緒に 40_検証 の起動の引数の注に足す。理由: 表示の種類ごとにシーンを分けずに済み、Material / Lighting のデバッグ表示（FR-DBG-07）、Post / TAA のパネル（FR-DBG-10）、GI の Debug View（FR-DBG-11）も同じ引数で画像にできる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

3. `--debug-widget <パネル>/<ウィジェット>=<値>` の `<ウィジェット>` と `<値>` は、画面に出す表示名ではなく、パネルの定義の ID（FR-DBG-01 の `SetWidget(widget_id, value)` の `widget_id` と、`Enum` の項目の ID）で書く。決めたこと 2 の「ウィジェットの名前は Rendering Debugger に出す名前と同じ」は、パネルの名前（`Toon`）だけに当てはめ、ウィジェットと値は ID にする。この要件では、ウィジェットの ID は `view`（表示名「Toon View」）、値の ID は snake_case の `off`、`shading`、`shadow`、`gi_equalization`、`rim`、`emission`、`outline_only`（表示名は Off、Shading、Shadow、GI Equalization、Rim、Emission、Outline Only）。6 つの画像は、マニフェストの項目 `test_toon_debug_<値の ID>` に `"scene": "test_toon_upper_body"` と `"args": ["--debug-widget", "Toon/view=<値の ID>"]` を書いて描く（決めたこと 2 の `Toon/View=<表示の名前>` と `test_toon_debug_<表示の名前>` を、この形に直す）。パネルの定義の `Enum` は、項目ごとに ID と表示名の組を持つ。理由: 表示名には空白が入り（GI Equalization、Outline Only）、引数とマニフェストの項目名とファイル名にそのまま使えない。GI デバッグパネル（FR-DBG-11）の `GI/debugView=<表示>` と `test_cornell_box_gi_<表示>`、露出ヒストグラムと TAA 確認表示（FR-DBG-10）の `PostTaa/exposureHistogram=true` とも同じ書き方になる。
