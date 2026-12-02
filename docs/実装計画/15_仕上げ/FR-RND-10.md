# FR-RND-10 FXAA

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2）、D-PP-01、D-RND-11、D-ENG-52、D-ENG-61 (7)、D-ENG-62 (1)、D-CNV-06、D-TST-12、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) の Final pass の図、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の Camera の注、[coding-style](../../rules/coding-style.md) から作った。任意で、完成の定義に入らない。TAA（FR-RND-06）と Final pass（FR-PP-01）のあとに作る。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。カメラの Anti-aliasing は「TAA とジッタ」（FR-RND-06）で作った `RenderPipeline/AntiAliasingMode.h` の `AntiAliasingMode`（`None = 0`、`TemporalAntiAliasing = 1`。FXAA は後ろに足すと書いてある）、`Scene::Camera::anti_aliasing`（既定 TAA）、`RenderCamera::anti_aliasing`、`RenderView::anti_aliasing` を広げる。Final pass は「PP パイプラインの骨格と基本トーンマップ」（FR-PP-01）の `AddFinalPass()` と `Runtime/Shaders/PostProcess/Final.hlsl` に足す。

### 受け入れ条件（仕様書のまま）

(a) カメラの Anti-aliasing を None / FXAA / TAA で切り替えられる。インスペクタに 3 つの選択肢が出て、選んだ値がシーンの YAML に保存され、読み戻せる。(b) FXAA の画像が golden と画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）の範囲内。(c) 既定は TAA で、既存の画像テストの golden は変わらない

要件: FXAA。ポストプロセスの Final pass の `(FXAA)`（D-PP-01）。カメラの設定で、アンチエイリアスを None / FXAA / TAA から選ぶ（URP と同じ）。TAA は必須（FR-RND-06）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/AntiAliasingMode.h`（FR-RND-06 で作ったもの。足す） | `AntiAliasingMode::FastApproximateAntiAliasing = 2` | 後ろに足す（D-ENG-62 (1)。値を振り直さない）。表示名は URP の Camera の Anti-aliasing の項目名（`Fast Approximate Anti-aliasing (FXAA)`）。Inspector の並びは None、FXAA、TAA（決めたこと 3） |
| Scene | `Scene/Camera.h`（足す） | `Camera::anti_aliasing` の型情報 | enum の選択肢に FXAA が増える。既定は TAA のまま（決めたことの 1）。型情報と C# の生成物（`schema.json`）を作り直す |
| RenderPipeline | `RenderPipeline/PostProcess/FinalPass.h/.cpp`（FR-PP-01 で作ったもの。足す） | `FinalPassFeatures`、`SelectFinalPassFeatures(const RenderView&)` | Final pass で掛けるもの（Film Grain、Dither、FXAA）を、ビューから決める。`anti_aliasing` が FXAA のとき、Film Grain と Dither のあと、出力エンコードの前に FXAA を掛ける（14_ポストプロセスの図の順）。FXAA は近傍の画素を読むので、Film Grain と Dither を掛けた色を一度書き、FXAA を掛けて出力へ書く 2 つ目の描画にする（決めたこと 4） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（FR-RND-06 で変えたもの。確かめる） | — | `AddTemporalAntiAliasingPass` とジッタは `anti_aliasing` が TAA のときだけ（FR-RND-06 のまま）。FXAA と None では入れない |
| シェーダ | `Runtime/Shaders/PostProcess/Fxaa.hlsli` | `ApplyFxaa(Texture2D, SamplerState, float2 uv, float2 texel_size)` | FXAA の本体。式と定数（`FXAA_SPAN_MAX` 8、`FXAA_REDUCE_MUL` 1/8、`FXAA_REDUCE_MIN` 1/128）は URP の `FXAA.hlsl` と同じにし、出典の URL を付ける（D-CNV-06。決めたこと 5）。輝度は、出力エンコードの前の線形の色を sRGB に直してから Rec.709 の重みで求める |
| シェーダ | `Runtime/Shaders/PostProcess/FinalFxaa.hlsl` | `VSMain`、`PSMain` | 2 つ目の描画。`ApplyFxaa` のあと、`Final.hlsl` と同じ出力エンコードの関数を呼ぶ（置き場所は D-ENG-52） |
| テストシーン | `Tests/Scenes/test_fxaa.scene` | — | `test_taa`（FR-RND-06）と同じ配置で、カメラの Anti-aliasing だけを FXAA にしたもの（1 画像 1 シーン。FR-TOON-02 の決めたこと 4 の形）。作るときに 40_検証 §3.8 のシーンの表に足す |
| テスト | `Tests/Runtime.Tests/RenderPipeline/AntiAliasingModeTests.cpp`（FR-RND-06 で作ったもの。足す） | — | 3 つの設定で、TAA のパスの有無（Render Graph の出力。FR-RG-06）と `SelectFinalPassFeatures` の FXAA の有無が期待どおりになること。既定が TAA であること |
| テスト | `Tests/Runtime.Tests/Scene/CameraAntiAliasingSerializationTests.cpp` | — | 3 つの値それぞれで、シーンの YAML に書いて読み戻すと同じ値になる |
| テスト | `Tests/Editor.Tests/Inspector/CameraAntiAliasingViewModelTests.cs` | — | Camera の Inspector の Anti-aliasing の行に、None、FXAA、TAA の 3 つの選択肢が並ぶ（`InspectorViewModelBuilder` に型情報を渡して作る。決めたこと 6） |
| テスト | `Tests/Images/manifest.json`（足す） | — | `test_fxaa` の項目 |

### 手順

1. `AntiAliasingMode` に FXAA を足し、型情報と生成物を作り直す。テストを先に書く（下の 1、2、3）。
2. `SelectFinalPassFeatures` を作り、`AntiAliasingModeTests` を通す。
3. `Fxaa.hlsli`、`FinalFxaa.hlsl` と、Final pass の 2 つ目の描画を作る。
4. `test_fxaa.scene` を作り、ヘッドレス実行で候補を作る。
5. 既定（TAA）の 06〜14 の画像テストが元の候補（承認後は golden）のまま通ることを確かめる（(c)。D-TST-12 の (1)）。合否は、平均絶対誤差と最大誤差を `Tests/tolerances.json` の許容値と比べて自動で決める（D-TST-27）。`Tools/Test-Images.ps1` で回し、承認済みの画像の FAIL だけを止める（D-PH-69）。新しい候補は golden を作るときなので、利用者が承認する。進める役は、まとまりのマージ後に未承認の候補を一覧にして利用者に渡し、承認を待たずに次へ進む（D-TST-26）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/AntiAliasingModeTests.cpp
TEST_CASE("each anti-aliasing mode adds exactly the expected passes")
{
    using namespace SDEngine::RenderPipeline;
    struct Row { AntiAliasingMode mode; bool has_taa_pass; bool has_fxaa; };
    for (const Row row : {Row{AntiAliasingMode::None, false, false},
                          Row{AntiAliasingMode::FastApproximateAntiAliasing, false, true},
                          Row{AntiAliasingMode::TemporalAntiAliasing, true, false}})
    {
        const RenderView view = Tests::MakeTestView({.anti_aliasing = row.mode});
        const SDEngine::RenderGraph::RenderGraphSnapshot snapshot = Tests::BuildDeferredGraphSnapshot(view);   // デバイス無し
        CHECK(Tests::HasPass(snapshot, "TemporalAntiAliasing") == row.has_taa_pass);
        CHECK(SelectFinalPassFeatures(view).fxaa == row.has_fxaa);
    }
}

TEST_CASE("FXAA keeps its explicit enum value after TAA")
{
    CHECK(static_cast<int>(SDEngine::RenderPipeline::AntiAliasingMode::FastApproximateAntiAliasing) == 2);
    CHECK(SDEngine::Scene::Camera{}.anti_aliasing == SDEngine::RenderPipeline::AntiAliasingMode::TemporalAntiAliasing);
}

// Tests/Runtime.Tests/Scene/CameraAntiAliasingSerializationTests.cpp
TEST_CASE("camera anti-aliasing survives a scene yaml round trip for all three values")
{
    // None、FXAA、TAA のそれぞれで Camera を持つシーンを YAML に書いて読み戻し、値が同じであることと、
    // YAML の整数が 0、2、1 であることを確かめる
}
```

```csharp
// Tests/Editor.Tests/Inspector/CameraAntiAliasingViewModelTests.cs
[Fact]
public void CameraAntiAliasingRowOffersNoneFxaaAndTaa()
{
    // schema.json の Camera から InspectorViewModelBuilder で Inspector を作り、Anti-aliasing の行の選択肢の表示名が
    // None、Fast Approximate Anti-aliasing (FXAA)、Temporal Anti-aliasing (TAA) の 3 つで、この並びであることを確かめる。
    // FXAA を選ぶと SetFields の値が 2 になることも確かめる
}
```

- `Tests::BuildDeferredGraphSnapshot`、`HasPass` は、FR-RND-06 と GTAO と SSR（FR-RND-07。`ScreenSpacePassSkipTests`）のテストの関数を使う。パスの名前は FR-RND-06 の `AddTemporalAntiAliasingPass` が付けた名前に合わせる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) 選択・保存・読み戻し | `CameraAntiAliasingViewModelTests`（3 つの選択肢）、`CameraAntiAliasingSerializationTests`（YAML の往復）、`AntiAliasingModeTests`（値に応じたパス） | doctest と xUnit の結果（`Build/test-log.txt`） |
| (b) FXAA の画像 | マニフェストの `test_fxaa` を候補と比べる（≤ 1/255、≤ 8/255。承認前は候補との差） | `Build/test-results.txt` の L2 の行 |
| (c) 既定の TAA | `AntiAliasingModeTests` の既定の確認と、06〜14 の画像テストが元の候補のまま通ること | `Build/test-results.txt` |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- TAA とジッタ（FR-RND-06）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。Final pass）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera の欄）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 実装で確かめること

- Unity の URP のカメラの Anti-aliasing のシリアライズ名と値（URP は None 0、FXAA 1、SMAA 2、TAA 3）と、この型の値（None 0、TAA 1、FXAA 2）の違い。Unity のシーンを写すときの変換が要るかを、FR-RND-06 の型情報の名前と一緒に確かめ、要るなら変換の表を 1 か所に置く（値は振り直さない。D-ENG-62 (1)）。
- HDR 出力（AgX・HDR 出力 FR-PP-07）のとき、FXAA の輝度を出力エンコードの前の値で求めて縁が崩れないか。

### 決めたこと（2026-11-22）

1. アンチエイリアスの既定は TAA にして、今のシーンと画像テストの結果を変えない（D-PH-15）。
2. FXAA を作る（D-PH-22）。画像の条件は D-RND-11 に従う。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: enum の値は FXAA を後ろに足して 2 にし（D-ENG-62 (1)）、Inspector の選択肢の並びだけを URP と同じ None、FXAA、TAA にする（型情報の `meta` に表示の順を持つ）。理由: 保存済みのシーンの値を変えずに、見た目を URP にそろえられる。
4. 自己解決（D-PH-31）: FXAA は Final pass の中の 2 つ目の描画（Film Grain と Dither を掛けた色を中間のテクスチャに書き、FXAA と出力エンコードを掛けて出力へ書く）にし、FXAA を使わないときは今の 1 回の描画のまま。理由: 既定（TAA）の経路が変わらず golden が保たれ、ほかの画面全体のアンチエイリアス（SMAA など）を足すときも 2 つ目の描画を差し替えるだけで済む。
5. 自己解決（D-PH-31）: FXAA の式と定数は URP の `FXAA.hlsl` に合わせ、`Fxaa.hlsli` の 1 か所に置く。理由: URP と見比べやすく、品質の段を足すときも定数を変えるだけで済む。
6. 自己解決（D-PH-31）: (a) の「インスペクタに 3 つの選択肢が出る」は、型情報から Inspector の ViewModel を作るテスト（xUnit）で確かめ、UI 自動化（FlaUI）は足さない。理由: Inspector の行は型情報から自動で作る仕組み（FR-INS-02、FR-INS-05）を UI 自動化で確かめ済みで、ここで足すのは enum の値 1 つだけなので、遅い UI テストを増やさずに済む（D-PH-32 の (E)）。
