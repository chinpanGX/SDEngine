# FR-RND-04 影（CSM・シャドウアトラス）

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、§3.1 のパス表の 3）、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_shadows`、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-03 の注（Shadow Type、Depth Bias、Normal Bias）と S-10 の Shadows の値、D-RND-05（CSM 4 分割、テクセルスナップ、PCF 5×5、Point / Spot のシャドウアトラス）、D-PH-18（Shadow Type は No Shadows / Soft Shadows）、Q-TOON-04（トゥーンは影を受ける）、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、D-TST-11、D-TST-12、[coding-style](../../rules/coding-style.md) から作った。Light のコンポーネントの名前は「基本コンポーネントの Inspector 表示」（FR-INS-05）の作業の計画に合わせた（Shadow Type はそこで `shadowType` として作ってある）。

### 受け入れ条件（仕様書のまま）

確定: 影のテストシーン `test_shadows`（CSM 4 分割と、Point / Spot のシャドウアトラス）の画像テスト。`test_shadows` は、新しいテストシーンとして [40_検証.md](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）

`test_shadows` の中身は、40_検証 §3.8 の表にある（決めたこと 1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Light.h`（足す） | `SDEngine::Scene::Light` | FR-INS-05 で作った Shadow Type（`shadowType`。No Shadows / Soft Shadows）の下に、Depth Bias と Normal Bias を足す（S-03 の注）。Shadow Type が Soft Shadows のときだけ出す（`visibleIf`）。型情報の名前は Unity の Light のシリアライズ名から `m_` を除いたもの（D-ENG-61 (7)） |
| RenderPipeline | `RenderPipeline/RenderScene.h`（足す） | `RenderLight::casts_shadows`、`depth_bias`、`normal_bias` | `RenderExtractSystem`（FR-ECS-04）が Light から写す |
| RenderPipeline | `RenderPipeline/Shadows/ShadowSettings.h` | `SDEngine::RenderPipeline::ShadowSettings` | Max Distance（既定 150 m）、Cascade Count（既定 4）、Resolution（既定 2048）、Point / Spot のタイルの大きさ（`additional_light_tile_size`。既定 512。決めたこと 7）。S-10 の図の値を既定値にする。Render Pipeline Asset の Inspector（FR-INS-09）ができたら、そこから値を受け取る。それまではこの構造体の既定値を使う |
| RenderPipeline | `RenderPipeline/Shadows/CascadedShadowMap.h/.cpp` | `SDEngine::RenderPipeline::ComputeCascadeSplits()`、`ComputeCascadeProjection()`、`CascadedShadowSetup` | Directional の分割の範囲（対数と均等を半分ずつ混ぜる。λ = 0.5）と、分割ごとのライトの正射影を求める。分割の視錐台を囲む球で正射影の大きさを決め、射影の原点をシャドウマップのテクセルの単位にスナップして、カメラが動いても影が揺れないようにする（D-RND-05）。GPU を使わない |
| RenderPipeline | `RenderPipeline/Shadows/ShadowAtlas.h/.cpp` | `SDEngine::RenderPipeline::ShadowAtlas`、`AllocateShadowAtlas()` | Point / Spot の影を 4096 × 4096 の 1 枚のアトラスに割り当てる。Point は 6 面をアトラスに並べる。入りきらないときは、カメラに近いライトから残す。割り当ての結果（ライトごとのタイルの矩形と、面ごとのビュー射影）を返す。GPU を使わない。結果の配列は使い回す（毎フレームの確保をしない） |
| RenderPipeline | `RenderPipeline/Passes/ShadowMapPass.h/.cpp` | `SDEngine::RenderPipeline::AddShadowMapPass()` | パス 3。Shadow Type が Soft Shadows のライトだけ、CSM 配列（`D32_FLOAT` の 2D 配列、4 枚）とシャドウアトラス（`D32_FLOAT`）に深度を描く。ライトの Depth Bias と Normal Bias を掛ける。Reverse-Z（D-CNV-02）なので、クリアは 0、比較は `GREATER` |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | Shadows のスタブを、CSM とアトラスを PCF 5×5 で引く形に置き換える |
| RenderPipeline | `RenderPipeline/Passes/TransparentPass.cpp`（足す） | — | 透明物も同じ影を受ける（`Shadows.hlsli` を使う） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（足す） | — | パス 3 を GBuffer のあとに登録する |
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp`（足す） | 2D 配列の深度、深度の SRV、比較のサンプラ | CSM 配列のスライスごとの DSV と、配列全体の SRV。比較のサンプラ（`COMPARISON_GREATER_EQUAL`）を `CreateDefaultSamplers()`（FR-RHI-04）の決まった番号に足す |
| シェーダ | `Runtime/Shaders/ShadowCaster.hlsl` | `VSMain`、`PSMain` | 影の深度を描く。Normal Bias は頂点を法線方向にずらして掛ける。Depth Bias は PSO のラスタライザの深度バイアスで掛ける |
| シェーダ | `Runtime/Shaders/Shadows.hlsli` | `SampleCascadedShadow`、`SampleAtlasShadow`、`Pcf5x5`、`SelectCascade` | 影の参照。分割はビュー空間の深度で選ぶ。Deferred Lighting、Transparent、トゥーン（FR-TOON-03）が共有する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/CascadeSplitTests.cpp` | — | 分割の範囲（λ = 0.5）と、テクセルスナップ（カメラを 1 テクセル未満動かしても射影の原点が格子に乗る）の CPU テスト |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ShadowAtlasTests.cpp` | — | アトラスの割り当て（Point の 6 面、重ならない、入りきらないときにカメラに近い順に残す）の CPU テスト |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ShadowSettingsTests.cpp` | — | 既定値が S-10 の値（150、4、2048）であること |
| テストシーン | `Tests/Scenes/test_shadows.scene` | — | 40_検証 §3.8 の表のとおり。平面に柱と箱を奥まで並べ、4 つの分割の境目を画面に入れる。影を落とす Point と Spot を 1 つずつ置く。カメラと太陽の向きは固定 |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- PCSS と Contact Shadows は任意項目で、作らない（[任意/描画](../../仕様書/任意/描画.md)）。
- Light の Shadow Type、Depth Bias、Normal Bias は、仕様書（12_描画 の FR-RND-04、25_Inspector の S-03 の注）に足してある（D-PH-15、D-PH-18）。

### 手順

1. `ShadowSettings`、`ComputeCascadeSplits`、`ComputeCascadeProjection` を作る。テストを先に書く（下の 1、2）。
2. `ShadowAtlas` を作る。テストを先に書く（下の 3）。
3. `Scene::Light` に Depth Bias と Normal Bias を足し、型情報と C# の生成物を作り直す。`RenderLight` に写す。FR-INS-05 の UI テストの期待に 2 行を足す（Shadow Type が Soft Shadows のとき）。
4. RenderHardwareInterface に 2D 配列の深度と比較のサンプラを足す。
5. `ShadowCaster.hlsl`、`AddShadowMapPass` を作り、`Shadows.hlsli` で Deferred Lighting と Transparent の Shadows のスタブを置き換える。
6. `test_shadows.scene` を作り、ヘッドレス実行で候補を作る。
7. 前のテストシーンのライトの Shadow Type を確かめる（下の動作検証の表の D-TST-12 の行）。
8. `--count-allocations` で毎フレームのヒープ確保が 0 であることを確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/CascadeSplitTests.cpp
TEST_CASE("cascade splits blend logarithmic and uniform splits half and half")
{
    using namespace SDEngine::RenderPipeline;
    const auto splits = ComputeCascadeSplits({.near = 0.3f, .max_distance = 150.0f, .cascade_count = 4, .lambda = 0.5f});
    for (uint32_t index = 1; index <= 3; ++index)
    {
        const float ratio = static_cast<float>(index) / 4.0f;
        const float logarithmic = 0.3f * std::pow(150.0f / 0.3f, ratio);
        const float uniform = 0.3f + (150.0f - 0.3f) * ratio;
        CHECK(splits[index] == doctest::Approx(0.5f * logarithmic + 0.5f * uniform));
    }
    CHECK(splits[4] == doctest::Approx(150.0f));
}

TEST_CASE("cascade projection origin stays on the texel grid while the camera moves less than one texel")
{
    // カメラを 1/8 テクセルずつ 16 回動かし、分割ごとに、射影の原点 ÷ テクセルの大きさが整数（1e-4 以内）であることと、
    // 1 テクセル未満の移動では原点が変わらないことを確かめる
}

// Tests/Runtime.Tests/RenderPipeline/ShadowAtlasTests.cpp
TEST_CASE("point lights take six tiles and the atlas keeps the lights nearest to the camera")
{
    // 4096 × 4096 に入りきらない数の Point を置き、割り当てられたライトがカメラに近い順の先頭と一致し、
    // 各 Point が 6 つのタイルを持ち、タイルどうしが重ならないことを確かめる
}

// Tests/Runtime.Tests/RenderPipeline/ShadowSettingsTests.cpp
TEST_CASE("shadow settings default to the S-10 values")
{
    const SDEngine::RenderPipeline::ShadowSettings settings;
    CHECK(settings.max_distance == 150.0f);
    CHECK(settings.cascade_count == 4);
    CHECK(settings.resolution == 2048);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| `test_shadows` の画像テスト | ヘッドレス実行（FR-TST-01）で描き、候補（`Tests/Images/test_shadows.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする（`--gpu-validation`） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）テクセルスナップ | `CascadeSplitTests`（L1） | `Build/test-results.txt` の該当行 |
| （補助）アトラスの割り当て | `ShadowAtlasTests`（L1） | `Build/test-results.txt` の該当行 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: Shadows のスタブを本物に替えるので、前のテストシーン（`test_furnace`、`test_clustered_lights` など）のライトは Shadow Type を No Shadows にして保存し、候補画像を変えない（FR-INS-05 の Light の `shadowType` の既定は No Shadows なので、既定のままのシーンは変わらない） | `Build/test-results.txt` の L2 の行（前のシーンが候補のまま PASS） |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。`--count-allocations`） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03。Point / Spot ライトと透明パス）
- テストシーンの一覧（FR-TST-04）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Light の Shadow Type）

### 実装で確かめること

- Depth Bias と Normal Bias の型情報の名前（Unity の Light のシリアライズ名を Unity のファイルで確かめ、`m_` を除いて付ける。D-ENG-61 (7)。手順は決めたこと 8）。
- Depth Bias の値を PSO のラスタライザの深度バイアスにどう写すか（Unity の「テクセルの大きさに比例する」掛け方に合わせる。出典をコメントに書く）。
- 4 つの分割の境目で影の濃さが段になるか（段になるときも、境目のブレンドは足さない。D-RND-05 に無いため）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_shadows` は、平面に柱と箱を並べ、奥まで続く列で 4 つの分割の境目が画面に入るようにする。Point と Spot を 1 つずつ置き、どちらも影を落とす。カメラと太陽の向きは固定。
2. CSM の既定値は S-10 の図の値（Max Distance 150 m、Cascade Count 4、Resolution 2048）。分割は対数と均等を半分ずつ混ぜる（λ = 0.5）。
3. シャドウアトラスは 4096 × 4096 の 1 枚で、Point は 6 面をアトラスに並べる。入りきらないときは、カメラに近い順に残す。
4. ライトごとの影の有無は、Unity と同じく Light の Shadow Type（No Shadows / Soft Shadows）で持つ。仕様書を先に直す（直してある）。
5. 深度バイアスは、Unity と同じく Light の Depth Bias と Normal Bias で持つ。仕様書を先に直す（直してある）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

6. 自己解決（D-PH-31）: 既定値は Unity の Light と同じ Depth Bias 1、Normal Bias 1、範囲はどちらも 0〜10（型情報の `meta` の min、max）。値は `Scene::Light` のフィールドの初期値と `meta` に置き、`test_shadows` の画像を最後の人の確認で見て決める。理由: Unity のシーンの値をそのまま写せ、変えるときも 1 か所で済む。
7. 自己解決（D-PH-31）: Point / Spot のタイルは固定の 1 つの大きさにし、既定は 512 × 512（Point は 1 面ごとに 512 × 512 を 6 枚。4096 × 4096 のアトラスに 64 枚入る）。値は `ShadowSettings` の `additional_light_tile_size` に置く。カメラからの距離で変える形や Render Pipeline Asset の欄は、要るようになったら `ShadowSettings` に足して渡す。理由: 割り当てが単純なままで、あとで欄を足すときも `ShadowSettings` を通して渡すだけで済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

8. 「Unity のファイルで確かめる」の手順は、固定露出と暫定トーンマップ（FR-RND-02）の決めたこと 5 に従う（docs に書いてある名前と値を正とし、無いものはこの PC の Unity 6000.6.10f1 のインストール先のファイルを読んで確かめ、確かめられないときは docs の値で進めて報告に書く）。

### 決めたこと（2026-12-04。利用者の決定）

9. `test_shadows` と `test_shadows_cascades` の候補を、今の描画で作り直す（D-TST-31）。作り直す前に、合わなくなった原因が意図した別の変更によるものかを確かめる。原因がセルルックの見た目の誤り（D-TOON-11）と同じなら、先にそちらを直す。承認は利用者があとで画像の一覧で行う（D-TST-26）。
