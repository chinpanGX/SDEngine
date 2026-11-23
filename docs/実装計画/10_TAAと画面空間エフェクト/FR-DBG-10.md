# FR-DBG-10 露出ヒストグラムと TAA 確認表示

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§3.5（登録内容の渡し方）、§4 の「パネルと、先に要る機能」の表、S-07 の図）、D-DBG-02、D-DBG-03、D-DBG-06、Q-DBG-01、Q-DBG-04、D-EDT-09、D-ENV-09、D-ENG-52、D-ENG-62、D-TST-04、D-TST-11、[40_検証](../../仕様書/品質/40_検証.md) §2 の注（起動の引数）から作った。名前は 03 の作業の計画（`IDebugPanel`、`SDENGINE_DEBUG_PANEL`、`DebugPanelService`、`RenderingDebuggerViewModel`）、06 の FR-SV-08 と FR-DBG-07（`DebugViewMode`、`DebugViewSettings`、`DebugViewPass`、`--debug-view`）、09 の FR-PP-03（`ExposureState`、`ExposurePasses`）、この まとまりの FR-RND-06（`TemporalAntiAliasingPass`、`TemporalHistory`、`test_taa`）に合わせた。モーションベクトルと TAA の表示があるので、D-PH-14 で TAA とジッタ（FR-RND-06）のあとに移した。

### 受け入れ条件（仕様書のまま）

1. 表示ごとの画像テスト（D-TST-04 の画像テスト行）。

要件: 露出のヒストグラム（Exposure（自動・物理カメラ）のあと）、モーションベクトル、TAA の確認用の表示（TAA とジッタのあと）。露出のヒストグラムは、ランタイムが画面に重ねて描く（D-DBG-06）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/PostTaaDebugPanel.cpp` | `SDEngine::RenderPipeline::PostTaaDebugPanel` | `IDebugPanel`（FR-DBG-01）。タブ名は「Post / TAA」（S-07 の図）。ウィジェットは 4 つ: 表示を選ぶ `Enum`（ID `view`。None、Motion Vectors、TAA History Rejection）、露出のヒストグラムを重ねる `Bool`（ID `exposureHistogram`）、ジッタを止める `Bool`（ID `freezeJitter`）、今の EV100 を出す `ReadOnlyValue`（`ExposureState` の読み戻し）。表示の `Enum` は `DebugViewSettings`（FR-SV-08）の `DebugViewMode` を読み書きし（Scene View の Debug のドロップダウンと同じ値。ほかの表示が選ばれているときは None と出す）、2 つの `Bool` は `PostTaaDebugSettings` を読み書きする（決めたこと 1、3）。`SDENGINE_DEBUG_PANEL` で自己登録する（既存ファイルを変えない） |
| RenderPipeline | `RenderPipeline/Debug/PostTaaDebugSettings.h` | `SDEngine::RenderPipeline::PostTaaDebugSettings` | パネルだけが持つ 2 つの bool（`show_exposure_histogram`、`freeze_jitter`）。表示の種類は持たない。ランタイムに 1 つ持ち、`DeferredRenderer` が読む（決めたこと 1、3） |
| RenderPipeline（足す） | `RenderPipeline/Debug/DrawMode.h`（FR-SV-08） | `DebugViewMode::MotionVectors`、`DebugViewMode::TaaHistoryRejection` | 全画面の表示の 2 つを `DebugViewMode` の後ろに足す（値は振り直さない。D-ENG-62 (1)。決めたこと 1） |
| RenderPipeline | `RenderPipeline/Debug/ExposureHistogramDebugPass.h/.cpp` | `AddExposureHistogramDebugPass` | 露出のヒストグラム（FR-PP-03 のヒストグラムのバッファ。128 ビン）の棒、Histogram Percentages の範囲（低い側と高い側の境の線）、今の EV と目標の EV の線を、最終出力の画面の下の帯に重ねて描く（D-DBG-06。HDRP の Exposure のデバッグ表示と同じ並び）。Final pass のあとに足す |
| RenderPipeline | `RenderPipeline/Debug/MotionVectorDebugPass.h/.cpp` | `AddMotionVectorDebugPass` | Motion Vectors（`R16G16_FLOAT`。D-RND-02）を、向きを色相、長さを明るさにして全画面に出す（色の付け方は URP の Rendering Debugger の Motion Vectors の表示に合わせる）。`DebugViewPass`（FR-SV-08）と同じく、露出とトーンマップを通さずに出力に写す |
| RenderPipeline | `RenderPipeline/Debug/TaaDebugPass.h/.cpp` | `AddTaaHistoryRejectionDebugPass` | `TemporalAntiAliasingPass` が書いた「近傍クリップで履歴を変えた量」（YCoCg の距離を 0〜1 にしたもの）をヒートマップ（黒 → 赤 → 黄 → 白）で全画面に出す |
| RenderPipeline（足す） | `RenderPipeline/TemporalAA/TemporalAntiAliasingPass.cpp`、`Runtime/Shaders/TemporalAA/TemporalAA.hlsl` | `TemporalAntiAliasingInputs::rejection_output` | 表示に TAA History Rejection を選んだときだけ、クリップで変えた量を `R16_FLOAT` の一時リソースに書く（選んでいないときは書き込み先を作らず、シェーダの分岐は定数で切る） |
| RenderPipeline（足す） | `RenderPipeline/DeferredRenderer.cpp` | — | `PostTaaDebugSettings` を見て、選んだ表示のパスだけを足す（選んでいないときは足さない）。ジッタを止めるときは、`GetHaltonJitter` の代わりに 0 を使う（TAA は動かしたまま） |
| Runtime.exe（足す） | `Runtime/Runtime/CommandLine.h/.cpp` | `--debug-view` の値 | ヘッドレス実行で表示を選ぶ。`--debug-view` は FR-SV-08 の引数に `motion_vectors` と `taa_history_rejection` を足す（`DebugViewMode` に足す名前。決めたこと 1）。ヒストグラムとジッタを止めるのは、専用の引数を足さず、汎用の `--debug-widget PostTaa/exposureHistogram=true`、`--debug-widget PostTaa/freezeJitter=true`（FR-DBG-09 の決めたこと 2、3。ウィジェットは ID で書く）で入れる。足した引数の名前は 40_検証 §2 の注に足す（「名前を書いていない引数は、作るときに名前を決めてこの注に足す」） |
| シェーダ | `Runtime/Shaders/Debug/`: `ExposureHistogram.hlsl`、`MotionVectors.hlsl`、`TaaHistoryRejection.hlsl` | `VSMain`、`PSMain`、`CSMain` | 各表示 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/PostTaaDebugPanelTests.cpp` | — | パネルのウィジェットの変更が `DebugViewSettings` の表示と `PostTaaDebugSettings` の 2 つの bool を書き換え、`WriteValues` が今の値と EV100 を返すこと |
| Tests | `Tests/Runtime.Tests/RenderPipeline/PostTaaDebugPassTests.cpp` | — | 選んでいないときに 3 つのデバッグのパスが Render Graph の出力（FR-RG-06）に無いこと。Motion Vectors の表示で、既知の動きの画素が期待の色になること（doctest の GPU のテスト。D-TST-11） |
| Tests | `Tests/Editor.Tests/Debugger/PostTaaDebugPanelViewModelTests.cs` | — | `Tests/Data/Debugger/debug_panel_post_taa.json`（C++ のテストの出力で作る共有のデータ。D-TST-09）から、Rendering Debugger のパネルの一覧に「Post / TAA」が現れ、4 つのウィジェットの部品になること |
| テストシーン | `test_pp_exposure`（FR-PP-03）、`test_taa`（FR-RND-06） | — | マニフェストに、表示ごとの項目（`test_pp_exposure_histogram`、`test_taa_motion_vectors`、`test_taa_history_rejection`、`test_taa_freeze_jitter`）を足す |

- WPF の画面は、登録内容から自動で組み立てる（D-DBG-02）ので、Editor の画面のファイルは足さない。
- 表示を選んでいないときは、デバッグのパスを RenderGraph に足さない。毎フレームのヒープ確保をしない（NFR-11）。
- シェーダは `Runtime/Shaders/` に置く（D-ENG-52 の (5)）。

### 手順

1. `PostTaaDebugSettings` と `PostTaaDebugPanel` を作り、自己登録する。`PostTaaDebugPanelTests` を先に書いて通す（下の 1）。定義の JSON を `Tests/Data/Debugger/debug_panel_post_taa.json` に書き出し、C# の `PostTaaDebugPanelViewModelTests` を通す。
2. `MotionVectorDebugPass` と `MotionVectors.hlsl` を作る。`PostTaaDebugPassTests` の Motion Vectors の分を通す（下の 2）。
3. `TemporalAntiAliasingPass` にクリップで変えた量の出力を足し、`TaaDebugPass` を作る。ジッタを止める切り替えを `DeferredRenderer` に足す。
4. `ExposureHistogramDebugPass` を作り、Final pass のあとに重ねる。
5. Runtime.exe に引数を足し、40_検証 §2 の注に名前を足す。表示ごとにヘッドレス実行で候補を作り、マニフェストに足す。
6. 表示を選んでいないときにパスが入らないテストを通す（下の 3）。`Tests\RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/PostTaaDebugPanelTests.cpp
TEST_CASE("the Post / TAA panel writes its widgets into the shared settings")
{
    SDEngine::RenderPipeline::DebugViewSettings view_settings;     // FR-SV-08。Scene View の Debug と共有
    SDEngine::RenderPipeline::PostTaaDebugSettings settings;
    SDEngine::RenderPipeline::PostTaaDebugPanel panel(view_settings, settings);

    panel.SetWidget("view", "motion_vectors");                   // 表示は DebugViewMode に書く（決めたこと 1）
    panel.SetWidget("exposureHistogram", true);
    panel.SetWidget("freezeJitter", true);
    CHECK(view_settings.GetDebugViewMode() == SDEngine::RenderPipeline::DebugViewMode::MotionVectors);
    CHECK(settings.show_exposure_histogram);
    CHECK(settings.freeze_jitter);
}

TEST_CASE("the panel reports the current EV100 as a read-only value")
{
    // ExposureState の読み戻しの値を 11.5 にすると、ReadOnlyValue のウィジェットが 11.5 を書く
}

// Tests/Runtime.Tests/RenderPipeline/PostTaaDebugPassTests.cpp
TEST_CASE("the motion vector view colors a known motion")
{
    // FR-RND-01 の MotionVectorTests と同じ配置（中央の箱を x に 8 画素動かす）で Motion Vectors の表示を描き、
    // 中央の画素の色が、右向きの色相と長さ 8 / width の明るさと 1/255 以内で一致する。背景（動き 0）は黒
}

TEST_CASE("debug passes are not in the render graph unless selected")
{
    // 表示 None、ヒストグラム false で 1 フレームを組み立て、3 つのデバッグのパスの名前が Render Graph の出力に無い
    // （カリングされたパスとしても残らない）。選ぶと、そのパスだけが現れる
}
```

```csharp
// Tests/Editor.Tests/Debugger/PostTaaDebugPanelViewModelTests.cs
[Fact]
public void Post_TAA_panel_is_built_from_the_registered_definition()
{
    // debug_panel_post_taa.json から RenderingDebuggerViewModel を作り、Panels に "Post / TAA" があり、
    // Enum、Bool、Bool、ReadOnlyValue の 4 つのウィジェットの ViewModel が並ぶ
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 表示ごとの画像テスト（ヒストグラム、モーションベクトル、TAA の 2 つ） | ヘッドレス実行（FR-TST-01）で、表示ごとに引数で選んで描き、`--compare <候補>` で候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。ヒストグラムは `test_pp_exposure` に重ねて描いた最終出力で比べる（D-DBG-06）。モーションベクトルと TAA の 2 つは `test_taa` で描く（動かし方は FR-RND-06 の決めたこと 1 の `--camera-motion`。引数はマニフェストの項目の `scene` と `args` に書く。FR-ANIM-02 の決めたこと 3）。GPU-Based Validation を有効にする | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （関連）パネルの組み立て | `PostTaaDebugPanelViewModelTests`（xUnit）で「Post / TAA」パネルが Rendering Debugger のパネルの一覧に現れる（FR-DBG-01 の ViewModel テストの形）。`PostTaaDebugPanelTests`（doctest）でウィジェットと設定の往復 | `Build/test-log.txt` の xUnit と doctest の結果 |
| （関連）選ばないときはパスを足さない | `PostTaaDebugPassTests` | `Build/test-log.txt` の doctest の結果 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- 描画モード切替とデバッグ表示（FR-SV-08。`--debug-view` と `DebugViewPass`）
- Exposure（自動・物理カメラ）（FR-PP-03。露出のヒストグラム）
- TAA とジッタ（FR-RND-06。モーションベクトルと TAA の表示。[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §4 の表）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、Render Graph 情報のデバッガ連携（FR-RG-06）

### 実装で確かめること

- URP の Rendering Debugger の Motion Vectors の表示の色の付け方と、表示名（URP の `DebugFullScreenMode` などの項目名）。確かめた版とファイルをコメントに書く。
- HDRP の Exposure のデバッグ表示（ヒストグラムの棒、Percentages の範囲、今と目標の EV の線）の並びと色。確かめた版とファイルをコメントに書く。
- ヒストグラムのバッファ（FR-PP-03）を、Final pass のあとのパスから読めること（同じフレームの計測の結果を読む。読み戻しではなく GPU の上で読む）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 露出のヒストグラムは、ランタイムが画面に重ねて描く。WPF のパネルは表示を選ぶだけにする（D-DBG-06）。
- TAA の確認用の表示は、近傍クリップで履歴を変えた量のヒートマップと、ジッタを止めた表示の 2 つ。
- モーションベクトルの表示も TAA とジッタ（FR-RND-06）のあとに作る（29 §4 の表のとおり）。D-PH-14 でこの要件ごと FR-RND-06 のあとに移したので、すべての表示をこの要件の中で判定する。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: Motion Vectors と TAA History Rejection は全画面の表示なので、`DebugViewMode` の後ろに足し（値は振り直さない。D-ENG-62 (1)）、Scene View の Debug のドロップダウンと共有する（Q-DBG-04 と同じ扱い。ツールバーの一覧にも出る）。ヒストグラムを重ねるかとジッタを止めるかは、重ねる表示と切り替えなので、パネルだけが持つ `PostTaaDebugSettings` の bool にする。ヘッドレスでは、全画面の表示は `--debug-view`、2 つの bool は `--debug-widget`（FR-DBG-09 の決めたこと 2）で選ぶ。理由: 全画面の表示を 1 つの enum に集めたまま、重ねる表示は enum を増やさずにパネルの bool を足すだけで増やせる。
2. 自己解決（D-PH-31）: 露出のヒストグラムは、Scene View とヘッドレスの最終出力にだけ重ね、Game View には重ねない。重ねるかの判定は、ビューの種類（`RenderView` の Scene / Game / ヘッドレス）を見る 1 つの関数に置く。理由: Game View の上のオーバーレイは任意の Rendering Debugger のオーバーレイ（FR-DBG-12）の範囲なので、そのときにこの関数の条件を変えるだけで Game View にも出せる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

3. 表示の種類（None、Motion Vectors、TAA History Rejection）は、決めたこと 1 のとおり `DebugViewMode`（FR-SV-08）の後ろに足した値で持ち、`PostTaaDebugSettings` は持たない。`PostTaaDebugSettings` は、ヒストグラムを重ねるかとジッタを止めるかの 2 つの bool だけにする。パネルの表示の `Enum` は `DebugViewSettings` の値を読み書きする（Scene View の Debug のドロップダウンと同じ値。パネルの 3 つ以外が選ばれているときは None と出す）。作るファイルとクラスの表とテストコードにあった `PostTaaDebugDisplay` と `settings.display` は、決めたこと 1 より前の書き方なので、この形に直した。ウィジェットの ID は `view`、`exposureHistogram`、`freezeJitter`、`--debug-widget` の bool の値は `true` で書く（FR-DBG-09 の決めたこと 3、GI デバッグパネル（FR-DBG-11）の `rayVisualization=true` と同じ）。理由: 全画面の表示の値を 1 か所に集め、Scene View とパネルで同じ表示が別々の値を持つことを防ぐ。
