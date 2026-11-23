# FR-DBG-07 Material / Lighting のデバッグ表示

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§3.5（登録内容の渡し方）、§4 の「パネルと、先に要る機能」の表）、Q-DBG-01（ウィジェットの種類）、Q-DBG-04（Scene View の Debug と設定を共有する）、D-DBG-02（パネルを C++ から登録する）、D-EDT-09、D-ENV-09（自己登録で足し、既存ファイルを触らない）、D-ENG-52（シェーダの置き場所）、D-TST-04、D-TST-11 から作った。名前は 03 の作業の計画（`IDebugPanel`、`SDENGINE_DEBUG_PANEL`、`DebugPanelService`、`RenderingDebuggerViewModel`）と FR-SV-08（`DebugViewMode`、`DebugViewSettings`、`DebugViewPass`）に合わせた。

### 受け入れ条件（仕様書のまま）

表示ごとの画像テスト（D-TST-04 の画像テスト行）。Scene View の Debug の設定と共有する（Q-DBG-04）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/MaterialDebugPanel.cpp` | `SDEngine::RenderPipeline::MaterialDebugPanel` | `IDebugPanel`（FR-DBG-01）。タブ名は Material。Material の表示の項目（None、Albedo、Normal、Smoothness、Metallic、Ambient Occlusion）を選ぶ `Enum` のウィジェット 1 つ。値は `DebugViewSettings`（FR-SV-08）を読み書きする。`SDENGINE_DEBUG_PANEL` で自己登録する（既存ファイルを変えない） |
| RenderPipeline | `RenderPipeline/Debug/LightingDebugPanel.cpp` | `SDEngine::RenderPipeline::LightingDebugPanel` | タブ名は Lighting。Lighting の表示の項目（None、ライティングのみ、CSM の分割）を選ぶ `Enum` のウィジェットと、クラスタのライトの上限を超えて捨てた数（FR-RND-03 の `LightingStats`）を出す `ReadOnlyValue` のウィジェット（表示の項目とは別）。自己登録する |
| RenderPipeline | `RenderPipeline/Debug/DrawMode.h`（足す） | `DebugViewMode` | FR-SV-08 の値の後ろに、`Smoothness`、`Metallic`、`AmbientOcclusion`、`LightingOnly`、`ShadowCascades` を足す（値は振り直さない。D-ENG-62 (1)）。名前は URP の Rendering Debugger にそろえる |
| RenderPipeline | `RenderPipeline/Passes/DebugViewPass.cpp`（足す） | — | Smoothness（GBuffer2 の A）、Metallic（GBuffer1 の R）、Ambient Occlusion（GBuffer1 の A）を灰色で出す。CSM の分割は、画素のビュー空間の深度から選ばれる分割（FR-RND-04 の `SelectCascade`）を 4 色で塗り、ライティングの結果に掛ける（露出とトーンマップの扱いは「ライティングのみ」と同じ） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | 「ライティングのみ」のとき、Albedo を白にして、拡散と鏡面の直接光と環境光を足す（決めたこと 2）。そのあとに露出とトーンマップを通す（決めたこと 4） |
| シェーダ | `Runtime/Shaders/DebugView.hlsl`（足す） | — | 上の項目の出力 |
| シェーダ | `Runtime/Shaders/DeferredLighting.hlsl`（足す） | — | 「ライティングのみ」の切り替え（定数で選ぶ） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugViewSettingsTests.cpp`（FR-SV-08 で作ったものに足す） | — | パネルのウィジェットの変更（`SetWidget`）と Scene View からの変更が、同じ `DebugViewSettings` を書き換え、パネルの `WriteValues` が今の値を返すこと（Q-DBG-04） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugViewTests.cpp`（FR-SV-08 で作ったものに足す） | — | Smoothness、Metallic、Ambient Occlusion が、既知のマテリアルの値と一致すること（doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Editor.UiTests/Integration/DebugViewSharingTests.cs` | — | プロセスをまたぐ形（L2-i）: エディタの Rendering Debugger のパネルで変えると Scene View のツールバーの Debug の選択が変わり、その逆も同じ |
| テストシーン | FR-SV-08 の `test_debug_view.scene` と、FR-RND-04 の `test_shadows.scene` | — | マニフェストに、表示ごとの項目（`test_debug_view_smoothness`、`_metallic`、`_ambient_occlusion`、`_lighting_only`、`test_shadows_cascades`）を足す |

- 表示の項目は、仕様書に書かれた 7 つ（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割）だけにする。Albedo と Normal は FR-SV-08 で作ってある。
- Ambient Occlusion は、GTAO と SSR（FR-RND-07）ができたら、GTAO と掛け合わせた値に変える。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- WPF の画面は、登録内容から自動で組み立てる（D-DBG-02）ので、Editor の画面のファイルは足さない。

### 手順

1. `DebugViewMode` に 5 つの値を足し、`DebugViewPass` と `DebugView.hlsl` で Smoothness、Metallic、Ambient Occlusion を出す。`DebugViewTests` に足して通す（下の 2）。
2. 「ライティングのみ」と CSM の分割を作る。
3. `MaterialDebugPanel` と `LightingDebugPanel` を作り、自己登録する。`DebugViewSettingsTests` に足して通す（下の 1）。
4. Scene View のツールバーの Debug のドロップダウン（FR-SV-08）に、足した 5 つの項目が出ることを確かめる（項目の一覧を同じ `DebugViewMode` から作っているので、ツールバーのコードは変えない）。
5. 表示ごとにヘッドレス実行で候補を作り、マニフェストに足す。
6. プロセスをまたぐ統合テストを書く（下の 3）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/DebugViewSettingsTests.cpp（Q-DBG-04）
TEST_CASE("the material panel and the scene view share one debug view setting")
{
    SDEngine::RenderPipeline::DebugViewSettings settings;
    SDEngine::RenderPipeline::MaterialDebugPanel panel(settings);

    panel.SetWidget(MATERIAL_MODE_WIDGET, DebugViewMode::Metallic);
    CHECK(settings.GetDebugViewMode() == DebugViewMode::Metallic);   // パネル → Scene View の値

    settings.SetDebugViewMode(DebugViewMode::Albedo);                 // Scene View から変える
    CHECK(ReadEnumWidget(panel, MATERIAL_MODE_WIDGET) == DebugViewMode::Albedo);  // パネルの WriteValues が今の値
}

TEST_CASE("the lighting panel shows the dropped light count as a read-only value")
{
    // LightingStats の dropped_light_count を 3 にすると、パネルの ReadOnlyValue のウィジェットが 3 を書く
}

// Tests/Runtime.Tests/RenderPipeline/DebugViewTests.cpp（足す）
TEST_CASE("smoothness, metallic and occlusion debug views write the material values")
{
    // Metallic 0.3、Smoothness 0.6、Occlusion 0.8 の平面を描き、それぞれの表示の中央の画素が値と 1/255 以内
}
```

```csharp
// Tests/Editor.UiTests/Integration/DebugViewSharingTests.cs（L2-i）
[IntegrationFact]
public void Changing_the_material_panel_updates_the_scene_view_toolbar()
{
    // Rendering Debugger の Material パネルで Smoothness を選ぶと、Scene View のツールバーの Debug が Smoothness になる。
    // ツールバーで Albedo を選ぶと、パネルの値が Albedo になる
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 表示ごとの画像テスト | 7 つの表示の項目ごとに、ヘッドレス実行（FR-TST-01）で同じシーンを描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。CSM の分割は `test_shadows` で描く。Albedo と Normal は FR-SV-08 の項目をそのまま使う | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| Scene View の Debug の設定と共有する | `DebugViewSettingsTests`（L1）で、パネルのウィジェットを変えると Scene View の値が変わり、その逆も同じになることを確かめる。プロセスをまたぐ形は、`DebugViewSharingTests`（L2-i）でメッセージの往復を確かめる | `Build/test-results.txt` の該当行 |
| （補助）マテリアルの値 | `DebugViewTests` の Smoothness、Metallic、Ambient Occlusion（doctest の GPU のテスト） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）（§4 の表）
- 描画モード切替とデバッグ表示（FR-SV-08）

### 実装で確かめること

- URP の Rendering Debugger の Material と Lighting の表示の名前（`DebugMaterialMode`、`DebugLightingMode` の項目名）を、URP のソースで確かめて `DebugViewMode` の名前と表示名にそろえる。取得日と版をコメントに書く。
- CSM の分割の 4 色（URP の Rendering Debugger の色に合わせる）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 表示の項目は、仕様書に書かれた 7 つ（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割）だけにし、名前は URP の Rendering Debugger にそろえる。
2. 「ライティングのみ」は、Albedo を白にして、拡散と鏡面の直接光と環境光を足したもの（URP の Lighting Debug Mode と同じ考え方）。
3. Ambient Occlusion は GBuffer1 の A（Occlusion）を出し、GTAO（FR-RND-07）ができたら掛け合わせた値に変える。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 「ライティングのみ」と「CSM の分割」は、Deferred Lighting の結果に固定露出と暫定トーンマップ（FR-RND-02）を通して出す（URP の Lighting Debug Mode と同じ）。Material の表示（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion）は、FR-SV-08 の決めたこと 1 のとおり通さない。通すかどうかは `DebugViewMode` ごとに答える 1 つの関数（`UsesExposureAndTonemap(DebugViewMode)`）で決め、`DeferredRenderer` はその結果でパスを登録する。理由: 項目ごとの扱いが 1 か所にまとまり、あとで項目を足すときも関数に 1 行足すだけで済む。
5. 自己解決（D-PH-31）: `DebugViewSettings` のデバッグ表示は 1 つの値（`DebugViewMode`）のままにし、Material と Lighting は同時に選べない。Material のパネルと Lighting のパネルは同じ値を読み書きし、今の値が自分の項目に無いパネルは None を出す（片方で選ぶと、もう片方は None になる）。理由: Scene View の Debug のドロップダウン（S-05）と `SetViewOptions` の `renderMode.debugViewMode`（FR-SV-08 の決めたこと 4）が 1 つの値なのでそろい、同時に選ぶ形が要るようになったら `renderMode` に値を後ろに足して広げられる。
