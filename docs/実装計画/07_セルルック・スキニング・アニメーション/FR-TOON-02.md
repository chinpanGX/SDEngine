# FR-TOON-02 MToon のシェーディング

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 とその注、§1 の「先に要るもの」）、D-TOON-04、Q-TOON-03、Q-TOON-06、D-TOON-09（SH9 ができるまで定数の環境光。草案 03）、D-TST-07、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、D-TST-11、D-TST-12、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_toon`、[coding-style](../../rules/coding-style.md) から作った。名前は「Deferred 描画の骨格」（FR-RND-01）、「固定露出と暫定トーンマップ」（FR-RND-02）の骨組みに合わせた。

### 受け入れ条件（仕様書のまま）

(1) 画像テスト（D-TST-04 の画像テスト行）。(2) シェーディング関数を C++ と HLSL の共通ヘッダに置き、CPU 参照実装との一致 ≤ 1e-5（L1。Q-TOON-06）。(3) GPU のシェーディング結果を読み戻し、CPU 参照実装と成分ごとに比べる: \|gpu − cpu\| ≤ 1e-4 × max(1, \|cpu\|)（1 未満は絶対誤差、1 以上は相対誤差。GPU の浮動小数の誤差のぶん、(2) より緩い）。暫定値（案）で進め、測った最大誤差を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。(4) UniVRM（URP の MToon10）で同じモデルを表示して見比べる（L3。D-TOON-04、D-TST-07）のは、`test_toon` の 1 シーンだけを、最後の人の確認で 1 回行う。ほかの MToon の条件は (1)〜(3) で判定する

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/MToonShading.h` | `MToonShadingFactor()`、`MToonDirectLight()`、`MToonGlobalIllumination()`、`MToonRim()`、`MToonEmission()`、`MToonShade()` | `VRMC_materials_mtoon` 1.0 の式。Lit / Shade の色（係数 × テクスチャ）、Shading Shift / Shading Toony、影の受け（影の減衰を掛けた陰影の係数）、GI Equalization、Emission、Normal Map（法線は呼ぶ側で求めて渡す）、MatCap、Parametric Rim、Rim Lighting Mix。入力は `MToonSurface`（法線、視線、UV から引いた各色）と `MToonLight`（光の向き、色、影の減衰）と `MToonSh9`（9 係数）の構造体。C++ と HLSL の両方がそのまま読む（Q-TOON-06）。テクスチャを引く処理は持たない（引いた値を受け取る） |
| 共通ヘッダ（C++ だけ） | `Runtime/Shaders/HlslCompat.h` | `float3`、`dot`、`saturate`、`lerp`、`normalize` ほか | C++ で共通ヘッダを読むための、HLSL の型と組み込み関数の最小の写し（float の計算を HLSL と同じ順にする）。`MToonShading.h` が `#ifndef __HLSL_VERSION` のときだけ読む |
| RenderPipeline | `RenderPipeline/Toon/MToonReference.h/.cpp` | `SDEngine::RenderPipeline::MToonReference::Shade()` | CPU 参照実装。共通ヘッダを使わずに、`VRMC_materials_mtoon` 1.0 の式を double で別に書く（同じ間違いをしないため）。受け入れ条件 (2)、(3) の比べる相手 |
| RenderPipeline | `RenderPipeline/Toon/MToonMaterialGpu.h/.cpp` | `SDEngine::RenderPipeline::MToonMaterialGpu` | `MToonMaterialDesc`（FR-TOON-01）の値と、テクスチャの bindless の番号と `KHR_texture_transform` を GPU に置く（`LitMaterialGpu` と同じ置き方。FR-RND-01）。テクスチャは `TextureUploader::Upload`（FR-RHI-04）で載せる |
| RenderPipeline | `RenderPipeline/Toon/ToonAmbient.h/.cpp` | `SDEngine::RenderPipeline::ToonAmbient` | GI Equalization に渡す環境光。SH9 ができるまでは、Deferred 描画の骨格（FR-RND-01）の IBL のスタブと同じ一様な放射輝度（白、L = 1）を、SH9 の L0 の係数の形で返す（決めたことの 2）。「大気散乱の空と環境光」（FR-RND-05）のあとで SH9 に差し替える（D-TOON-09）。式は変えない |
| RenderPipeline | `RenderPipeline/Toon/ToonLightInput.h/.cpp` | `SDEngine::RenderPipeline::ToonLightInput` | ライトの色と強さ（物理単位。D-CNV-04）に露出（FR-RND-02 の `ComputeExposureFromEv100()`）を掛けた値を `MToonLight` にする（決めたことの 3） |
| RenderPipeline | `RenderPipeline/Toon/ToonDrawList.h/.cpp` | `SDEngine::RenderPipeline::ToonDrawList` | `RenderScene`（FR-ECS-04）の描画項目のうち、マテリアルが MToon のものを集める。毎フレームの確保をしない（D-ENG-37）。描く経路（パス 9 と 13）はトゥーンの描画経路とアルファ（FR-TOON-03）で作る。この要件では、Deferred Lighting のあとに不透明として 1 回描く最小の形（D-PH-17）を `ToonForwardPass` の名前で置く |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.h/.cpp` | `SDEngine::RenderPipeline::ToonForwardPass`（最小の形） | `DeferredRenderer`（FR-RND-01）がパス 8 の後に登録する。Scene Color に MToon を描く。深度は Depth Prepass の値で `EQUAL` 比較する前提を FR-TOON-03 で入れるので、この要件では深度を書いて `GREATER` で比べる |
| シェーダ | `Runtime/Shaders/MToon.hlsl` | `VSMain`、`PSMain` | 共通ヘッダを読んで MToon を描く。テクスチャは bindless で引き、`KHR_texture_transform` を当ててから引く。光は `ClusteredLighting.hlsli`（FR-RND-03）と `Shadows.hlsli`（FR-RND-04）で集めた Directional と Point / Spot を、ライトごとに `MToonDirectLight()` に渡して足す |
| シェーダ | `Runtime/Shaders/MToonReadback.hlsl` | `CSMain` | テスト用。入力の並び（構造化バッファ）に `MToonShade()` を掛け、結果をバッファに書く |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（足す） | — | Mesh Renderer のマテリアルが VRM の MToon のサブアセット（FR-TOON-01 の `ListSubAssets()`）のとき、描画項目に MToon の印を付ける |
| テスト | `Tests/Runtime.Tests/RenderPipeline/MToonShadingTests.cpp` | — | 下のテストコード |
| テストシーン | `Tests/Scenes/test_toon_upper_body.scene`、`test_toon_full_body.scene`（決めたこと 4） | — | 同梱のモデルを T ポーズのまま原点に置き、Directional ライト 1 灯と Point ライト 1 灯。カメラは正面の上半身と全身の 2 つ（決めたことの 1。[40_検証](../../仕様書/品質/40_検証.md) §3.8）。モデルは、エディタの「モデルのドラッグ配置」（FR-PLC-02）の道筋で置いたエンティティ（Mesh Renderer）として持つ。「ECS から RenderGraph への描画データ受け渡し」（FR-ECS-04）の `test_sponza.scene` と同じく、1 度生成して Git に入れる |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。共通ヘッダは C++ からも include するので、RenderPipeline と Runtime.Tests のインクルードパスに `Runtime/Shaders/` を通す（「SCGI のキャッシュ本体」FR-GI-03 の共通ヘッダと同じ置き方）。
- UV アニメーションは作らない（Q-TOON-03）。
- 物理単位のライトに露出を掛けて MToon の式に渡す形は、UniVRM との見比べ（L3）で最後に確かめる。
- スキニング（FR-TOON-05）ができるまで、モデルは変形しない（バインドポーズ＝ T ポーズのまま描く）。

### 手順

1. `HlslCompat.h` と `MToonShading.h` の空の関数（0 を返す）と、`MToonReference` を作る。テスト（下の 1、2）を先に書き、失敗を確かめる。
2. `MToonReference` を `VRMC_materials_mtoon` 1.0 の式から double で書く。式の項ごとに、仕様の該当の節をコメントに書く。
3. `MToonShading.h` を書き、テスト 1、2（受け入れ条件 (2)）を通す。
4. `MToonReadback.hlsl` とテスト 3（受け入れ条件 (3)）を作って通す。測った最大誤差を `Build/test-log.txt` に出す。
5. `MToonMaterialGpu`、`ToonAmbient`、`ToonLightInput`、`ToonDrawList`、`ToonForwardPass`（最小の形）、`MToon.hlsl` を作る。`RenderExtractSystem` に MToon の印を足す。
6. 同梱のモデルを置いた `test_toon_upper_body.scene` と `test_toon_full_body.scene` を、シーンの YAML（02_規約 §3.4）を直接書いて作り（D-TST-15）、読み込みのテストで開けることを確かめて Git に入れる。ヘッドレス実行で描き、候補の画像（`Tests/Images/`）とマニフェストの項目を作る（承認待ち）。
7. `RunTests.bat` を回し、L2 の `test_toon` の行と Debug Layer の数を確かめる。

### テストコード（`Tests/Runtime.Tests/RenderPipeline/MToonShadingTests.cpp`）

```cpp
// 入力の並び: 法線と光の向きの角度（0〜180 度を 15 度ごと）、影の減衰（0、0.5、1）、
// shadingShift（-1、0、1）、shadingToony（0、0.5、0.9、1）、giEqualization（0、0.9、1）、
// rimFresnelPower（0.5、5）、rimLift（0、0.3）、rimLightingMix（0、1）、色と SH9 は固定の値
static std::vector<MToonCase> MakeCases();

TEST_CASE("the shared MToon header compiled as C++ matches the double reference within 1e-5")  // (2)
{
    double max_error = 0.0;
    for (const MToonCase& c : MakeCases())
    {
        const float3 actual = MToonShade(c.surface, c.light, c.sh9);                            // 共通ヘッダ（float）
        const SDEngine::Double3 expected = SDEngine::RenderPipeline::MToonReference::Shade(c);  // 参照（double）
        max_error = std::max(max_error, MaxComponentError(actual, expected));
    }
    MESSAGE("max error: " << max_error);
    CHECK(max_error <= SDEngine::Tests::GetTolerance("mtoon_cpu"));  // 1e-5（Tests/tolerances.json）
}

TEST_CASE("each MToon term matches the reference on its own")  // (2) の補助。項ごとに切り分ける
{
    // MToonShadingFactor、MToonGlobalIllumination、MToonRim、MToonEmission を、項ごとの参照と比べる
}

TEST_CASE("MToon on the GPU matches the double reference within 1e-4 x max(1, |cpu|)")  // (3)。doctest の GPU のテスト（D-TST-11）
{
    // MakeCases() を構造化バッファに詰め、MToonReadback.hlsl で計算して読み戻す。
    // 成分ごとに |gpu - cpu| / max(1, |cpu|) の最大を求め、ログに出す（暫定値の記録）
    CHECK(max_scaled_error <= SDEngine::Tests::GetTolerance("mtoon_gpu"));  // 1e-4（暫定値）
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- 許容値は `Tests/tolerances.json` に名前を付けて足す（`mtoon_cpu` は 1e-5、`mtoon_gpu` は 1e-4。FR-TST-05）。`mtoon_gpu` は暫定値で、測った最大誤差を最後の人の確認に渡す。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 画像テスト | ヘッドレス実行（FR-TST-01）で `test_toon` の 2 つのカメラを描き、候補（`Tests/Images/test_toon*.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。`--debug-layer --gpu-validation` を付ける。2 つのカメラは `test_toon_upper_body.scene` と `test_toon_full_body.scene` に分ける（決めたこと 4） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| (2) 共通ヘッダの CPU 一致 ≤ 1e-5 | テスト 1、2（L1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行と、`Build/test-log.txt` の最大誤差 |
| (3) GPU と CPU の差 ≤ 1e-4 × max(1, \|cpu\|) | テスト 3（doctest の GPU のテスト。D-TST-11）。測った最大誤差を記録する（暫定値） | 同上と、最大誤差の記録（[実装で確定すること](../../仕様書/実装で確定すること.md) に渡す） |
| (4) UniVRM との見比べ（L3） | 最後の人の確認で 1 回行う（[99_人の確認](../99_人の確認.md)）。この要件では行わない | — |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- VRM 1.0 の読み込み（FR-TOON-01）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）、固定露出と暫定トーンマップ（FR-RND-02）
- テストシーンの一覧（FR-TST-04）、モデルのドラッグ配置（FR-PLC-02。`test_toon` を作るため）

### 実装で確かめること

- DXC が `.h` の拡張子の共通ヘッダを `#include` で読めること（読めなければ `.hlsli` にし、C++ からも同じファイルを読む）。
- 共通ヘッダの float の結果と double の参照の差が 1e-5 に入るか。`pow` と `exp` のような関数で入らないときは、項ごとのテストで場所を突き止めてから報告する（許容値は変えない。[build-and-test](../../rules/build-and-test.md)）。
- GI Equalization の向き（SH9 を引く法線と、平均を取る上下の向き）が、`VRMC_materials_mtoon` 1.0 の式と UniVRM の MToon10 で同じこと。違えば、仕様の式に合わせて報告する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_toon` は、同梱のモデルを T ポーズのまま原点に置き、Directional ライト 1 灯と Point ライト 1 灯、カメラは正面の上半身と全身の 2 つ。L3 の UniVRM との見比べも同じ配置にする。
2. SH9 ができるまでの定数の環境光は、FR-RND-01 の IBL のスタブと同じ一様な放射輝度を、SH9 の L0 の係数の形で渡す（差し替えのときに式を変えずに済む）。
3. ライトの色と強さに露出を掛けた値を MToon の式に渡し、Lit と同じ露出の基準で見えるようにする。UniVRM との見比べ（L3）で最後に確かめる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: `test_toon` は、画像ごとにシーンのファイルを分ける（`test_sky`、`test_time_of_day` のパターンと同じ扱い）。この要件で作るのは `test_toon_upper_body.scene` と `test_toon_full_body.scene`（同じ配置で、カメラだけが違う。各 1 つのカメラ）。トゥーンの描画経路とアルファ（FR-TOON-03）の専用の配置は `test_toon_alpha.scene`、アウトライン（FR-TOON-04）は幅モードとカメラの距離ごとのシーンに分け、FR-TOON-02 の候補画像を変えない（D-TST-12 の (1)）。同じシーンから表示や引数を変えて描く画像（FR-DBG-09 の 6 つの表示など）は、マニフェストの項目の `scene` と `args` で描く（FR-ANIM-02 の決めたこと 3）。40_検証 §3.8 の `test_toon` の行は、この `test_toon_*` の組を指すものと読む。理由: 1 画像 1 シーンのまま引数を増やさず、シーンを足すだけで画像を足せる。
5. 自己解決（D-PH-31）: MToon のシェーダは、決めたこと 3 のとおり露出を掛けた光で色を求め、Scene Color に書く直前に露出で割る（Tonemap が掛ける露出と打ち消す）。割る処理は `MToonShading.h` の 1 つの関数 `ToonExposureCompensate()` に置き、露出は Tonemap と同じ露出係数（固定露出と暫定トーンマップ（FR-RND-02）の `Exposure.hlsli`）を定数で受ける。Emission と MatCap は割ったあとに見える値が UniVRM と同じになる。UniVRM との見比べ（L3）で違って見えたら、この関数だけを差し替えて (b)（物理単位の光をそのまま渡し、露出は Tonemap だけで掛ける）に移れる。理由: 決めたこと 3 を変えずに露出が 2 回掛かるのを防げ、方式の切り替えが 1 か所で済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

6. Exposure（自動・物理カメラ）（FR-PP-03）で露出がプリエクスポージャに替わったあとは、決めたこと 3 と 5 の「露出」を、Lit と同じプリエクスポージャの係数（`Exposure.hlsli` の `GetPreExposure()`。前のフレームで求めた露出）にする。MToon は、光の色と強さに `GetPreExposure()` を掛けた値で色を求め、Scene Color（プリエクスポージャの掛かった値を持つ）にそのまま書く。Tonemap は露出を掛けなくなるので、`ToonExposureCompensate()` は割らずにそのまま返す形にする（関数と呼ぶ場所は残し、決めたこと 5 の (b) へ移るときの差し替えの口にする）。Emission と MatCap は今までどおり露出を掛けずに書き、見える値は FR-PP-03 の前と同じになる。直すのは FR-PP-03 の作業で、FR-PP-03 の決めたこと 11 に同じ内容を書いた。理由: 露出の出どころを Lit と 1 つにそろえ、露出が 2 回掛かることも 0 回になることもなく、固定露出のときの候補画像が変わらない（D-TST-12）。

### 決めたこと（2026-12-04。利用者の決定）

7. 今の描画が前より暗く、青寄りなのは誤り（D-TOON-11）。原因を調べて直す。影の候補が合わなくなったこと（FR-RND-04、D-TST-31）と同じ原因かも確かめる。直すまで `test_toon` の候補を作り直さない。見比べには `docs/1次情報/ビジュアルリファレンス/` の画像を使う。
