# FR-RND-06 TAA とジッタ

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、§3.1 のパス表と注、D-RND-01、D-RND-07、D-RND-10、Q-ANIM-05、Q-TOON-04、D-PH-15 の (3)）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注（アウトラインのにじみ）、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §3.1（D-PP-01 の順）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の Camera の注、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表と §3.8 の `test_taa`、[実装で確定すること](../../仕様書/実装で確定すること.md)、決定記録（D-ENG-59、D-ENG-62、D-TST-09、D-TST-11、D-TST-12）、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。名前は 02 の `Core/Math.h`（`Matrix4x4`）、06 の作業の計画（`DeferredRenderer`、`RenderView`、`FrameConstants`、`RenderScene`、`GpuTestContext`）、03 の `Scene/Camera.h`（FR-INS-05）、07 の `SkinnedVertexHistory`（FR-ANIM-03）、09 の `PostProcessPass`、`ExposurePasses`（FR-PP-01、FR-PP-03）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。
2. ジッタ列（Halton）が CPU の列と完全一致する。
3. 既知のオフセットでカメラを動かしたシーンで、履歴の再投影位置の誤差が 0.5 画素以下。
4. 静止カメラの時間安定性は、暫定値（案）「60 フレーム描き、画素ごとの標準偏差の平均 ≤ 1/255」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

要件: ジッタと TAA（YCoCg の近傍クリップ、履歴の再投影）。TAA の有効・無効は、URP と同じく Camera の Anti-aliasing（None / TAA。既定は TAA）で選ぶ。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/TemporalAA/JitterSequence.h/.cpp` | `SDEngine::RenderPipeline::GetHaltonJitter(uint32_t frame_index)`、`ApplyJitter(Matrix4x4 projection, Float2 jitter, uint32_t width, uint32_t height)` | Halton 列（基数 2 と 3）の先頭 8 点を繰り返す。値は画素の単位で −0.5〜0.5（`radical_inverse − 0.5`）。`ApplyJitter` は射影行列の x と y のずらしの項に `2 × jitter / 大きさ` を足す（Reverse-Z の射影でも同じ項。D-CNV-02）。CPU だけで求め、GPU には `FrameConstants` で渡す |
| RenderPipeline | `RenderPipeline/TemporalAA/TemporalHistory.h/.cpp` | `SDEngine::RenderPipeline::TemporalHistory` | 1 つのビューの履歴: 前のフレームの TAA の出力（`R16G16B16A16_FLOAT`。RenderGraph に `ImportTexture` で取り込む、フレームをまたぐリソース）、前のフレームのジッタを除いたビュー射影、前のフレームの露出（プリエクスポージャの比を戻すため。FR-PP-03）、ジッタのフレーム番号、履歴が有効か。大きさが変わったとき、カメラが切り替わったとき、Anti-aliasing を None から TAA にしたときは無効にする（最初のフレームは今の色をそのまま書く）。作り直しはそのフレームだけで、毎フレームは確保しない（NFR-11） |
| RenderPipeline | `RenderPipeline/TemporalAA/TemporalAntiAliasingPass.h/.cpp` | `SDEngine::RenderPipeline::AddTemporalAntiAliasingPass(RenderGraph&, const TemporalAntiAliasingInputs&)` | パス 14（TAA / Upscale）のうち TAA。コンピュートで、Scene Color、Motion Vectors、Depth、履歴を読み、出力の色を書く。手順は D-RND-07: 3×3 の近傍で最も手前の深度の画素の MV を使って履歴の UV を求め（再投影）、履歴を双三次で引き、近傍の YCoCg の最小・最大の箱で履歴をクリップし、今の色と混ぜる。出力は次のフレームの履歴にも写す。デバッグ表示（FR-DBG-10）のために、クリップで変えた量を書く出力を持てる形にしておく（この要件では書かない） |
| RenderPipeline | 同上 | `TemporalAntiAliasingInputs` | Scene Color、Motion Vectors、Depth の `TextureHandle` と、`TemporalHistory&`、混ぜる割合（URP の TAA の既定値に合わせる。「実装で確かめること」） |
| RenderPipeline（足す） | `RenderPipeline/RenderView.h` | `RenderView::anti_aliasing`、`RenderView::temporal_history` | ビューの Anti-aliasing（`AntiAliasingMode`）と、そのビューの `TemporalHistory*`（持ち主は呼ぶ側。Scene View、Game View、ヘッドレスのビューがそれぞれ 1 つ持つ）。`anti_aliasing` の既定は `None`（C++ で組むテストの `RenderView` の絵を変えないため。D-TST-12 の (1)） |
| RenderPipeline（足す） | `RenderPipeline/FrameConstants.h` | `FrameConstants::jittered_view_projection`、`jitter` | ラスタライズに使うジッタを掛けたビュー射影と、ジッタの値。今ある `view_projection` と `previous_view_projection` はジッタを除いたものとし、モーションベクトルはこの 2 つから求める（ジッタの分が MV に入らない）。GBuffer、Depth Prepass、Toon Forward、Toon Outline、Transparent、Sky の頂点シェーダは、位置に `jittered_view_projection` を使う |
| RenderPipeline（足す） | `RenderPipeline/DeferredRenderer.cpp` | — | `anti_aliasing` が `TAA` のとき、Exposure の計測（FR-PP-03）のあと、`PostProcessPass`（FR-PP-01）の Depth of Field の前に `AddTemporalAntiAliasingPass` を登録する（D-PP-01。パス 14）。`None` のときは登録せず、ジッタも 0 にする |
| RenderPipeline | `RenderPipeline/AntiAliasingMode.h` | `SDEngine::RenderPipeline::AntiAliasingMode` | `None = 0`、`TemporalAntiAliasing = 1`（D-ENG-62 (1)。値を明示し、振り直さない。任意の FXAA（FR-RND-10）は後ろに足す）。表示名は URP の Camera の Anti-aliasing の項目名 |
| RenderPipeline（足す） | `RenderPipeline/RenderScene.h` | `RenderCamera::anti_aliasing` | `RenderExtractSystem`（FR-ECS-04）が Camera から写す |
| Scene（足す） | `Scene/Camera.h` | `SDEngine::Scene::Camera::anti_aliasing` | FR-INS-05 で作った Camera に Anti-aliasing を足す。既定は TAA（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の Camera の注）。型情報の名前は Unity の URP のカメラのシリアライズ名から `m_` を除いたもの（D-ENG-61 (7)。「実装で確かめること」）。Inspector の並びは 25_Inspector の注のとおり |
| シェーダ | `Runtime/Shaders/TemporalAA/TemporalAA.hlsl` | `CSMain` | 上のパスの本体 |
| シェーダ | `Runtime/Shaders/TemporalAA/TemporalAA.hlsli` | `ComputeHistoryUv`、`ClipHistoryYCoCg`、`SampleHistoryBicubic` | 再投影、近傍クリップ、履歴の引き方。テスト用のシェーダからも同じ関数を呼ぶ |
| シェーダ | `Runtime/Shaders/Common/ColorSpaceYCoCg.hlsli` | `RgbToYCoCg`、`YCoCgToRgb` | YCoCg の変換 |
| シェーダ（テスト用） | `Runtime/Shaders/TemporalAA/TaaReprojectionReadback.hlsl` | `CSMain` | 与えた画素の並びについて、`ComputeHistoryUv` が返す履歴の UV をバッファに書く（FR-RND-02 の `ExposureReadback.hlsl` と同じ置き方） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/JitterSequenceTests.cpp` | — | 受け入れ条件 2 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/TaaReprojectionTests.cpp` | — | 受け入れ条件 3、4（doctest の GPU のテスト。D-TST-11）と、アウトラインのにじみの測定 |
| テストシーン | `Tests/Scenes/test_taa.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。細い線（幅 1 画素前後の棒を斜めに並べる）と、高いコントラストの縁（白と黒の板の境）を持つシーン。Camera の Anti-aliasing は TAA。Directional Light と固定露出。細かい中身は 40_検証 §3.8 に書き足す（手順 7） |

- 毎フレームのヒープ確保をしない（NFR-11、D-ENG-37）。履歴は `TemporalHistory` が持ち、作り直すのは大きさが変わったフレームだけ。
- パス 14 の「Upscale」（自前 TAAU と FSR / DLSS / XeSS）は「アップスケーラの選択」（FR-RND-08。15 仕上げ）で、このパスを広げて作る。この要件では、入力と出力の解像度は同じ。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52 の (5)）。

### 手順

1. `AntiAliasingMode` と `GetHaltonJitter`、`ApplyJitter` を作る。テストを先に書く（下の 1）。
2. `Scene::Camera` に Anti-aliasing を足し、`RenderCamera` と `RenderView` に写す。Inspector に出ることを、FR-INS-05 の Camera の表示のテストに足して確かめる。
3. `FrameConstants` にジッタを掛けたビュー射影を足し、位置を書く各パスの頂点シェーダを替える。`anti_aliasing` が `None` のときにジッタが 0 で、06〜09 の画像テストが候補のまま通ることを、ここで一度 `RunTests.bat` で確かめる。
4. `TemporalHistory`、`TemporalAA.hlsli`、`ColorSpaceYCoCg.hlsli`、`TemporalAntiAliasingPass` を作り、`DeferredRenderer` に登録する。
5. `TaaReprojectionReadback.hlsl` と `TaaReprojectionTests` を書いて通す（下の 2、3）。
6. 時間安定性とアウトラインのにじみの測定を書き、値をログに出す（下の 4、5）。
7. `test_taa.scene` を作って Git に入れ、40_検証 §3.8 の `test_taa` の行に中身を書き足す（仕様書の変更。D-PH-15 で決めた「中身は着手時に決め、40_検証 §3.8 に書く」）。ヘッドレス実行で候補を作る（承認待ち）。
8. 前のテストシーンの扱い（D-TST-12 の (1)）: `Tests/Scenes/` の今あるシーンのカメラに Anti-aliasing を None と書いて保存し直し、候補画像が変わらないことを `RunTests.bat` で確かめる。
9. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/JitterSequenceTests.cpp（受け入れ条件 2）
namespace
{
    // テストの中で独立に求める Halton 列（整数の割り算だけで作る）
    double RadicalInverse(uint32_t index, uint32_t base)
    {
        double result = 0.0;
        double fraction = 1.0 / base;
        for (uint32_t i = index; i > 0; i /= base)
        {
            result += (i % base) * fraction;
            fraction /= base;
        }
        return result;
    }
}

TEST_CASE("the jitter sequence matches the first 8 Halton (2, 3) points repeated")
{
    constexpr uint32_t SEQUENCE_LENGTH = 8;
    for (uint32_t frame = 0; frame < SEQUENCE_LENGTH * 3; ++frame)
    {
        const uint32_t index = frame % SEQUENCE_LENGTH + 1;  // 0 番目（0, 0）は使わない
        const SDEngine::Float2 expected = {
            static_cast<float>(RadicalInverse(index, 2) - 0.5),
            static_cast<float>(RadicalInverse(index, 3) - 0.5)};
        const SDEngine::Float2 actual = SDEngine::RenderPipeline::GetHaltonJitter(frame);
        CHECK(actual.x == expected.x);  // 完全一致
        CHECK(actual.y == expected.y);
    }
}

TEST_CASE("ApplyJitter shifts a projected point by exactly the jitter in pixels")
{
    // ジッタ (0.25, -0.5) を掛けた射影で、ビュー空間の点の画素の位置が、掛けない射影の位置から (0.25, -0.5) 画素ずれる（1e-4 画素以内）
}

// Tests/Runtime.Tests/RenderPipeline/TaaReprojectionTests.cpp（受け入れ条件 3）
TEST_CASE("history reprojection lands within half a pixel after a known camera offset")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    TaaTestScene scene = MakeTaaMarkerScene();  // 目印の小さな箱を既知のワールド位置に並べる
    TemporalHistory history;
    RenderTaaFrame(gpu, scene, history, 256, 256);  // 1 フレーム目
    scene.camera.position += KNOWN_CAMERA_OFFSET;   // 例: (0.05, 0.02, 0) m
    const auto frame = RenderTaaFrame(gpu, scene, history, 256, 256);

    const std::vector<SDEngine::Float2> history_uvs = ReadBackHistoryUvs(gpu, frame, MarkerPixels(scene));
    for (const auto& [index, marker] : std::views::enumerate(scene.markers))
    {
        const SDEngine::Float2 expected = ProjectToPixel(scene.previous_unjittered_view_projection, marker.world_position, 256, 256);
        const float error = Length(history_uvs[index] * 256.0f - expected);
        LogInfo("taa reprojection marker {}: {:.4f} px", index, error);
        CHECK(error <= GetTolerance("taa_reprojection_pixels"));  // 0.5（Tests/tolerances.json）
    }
    CHECK(gpu.GetDebugMessageCount() == 0);
}

// 受け入れ条件 4（暫定値。値を記録する）
TEST_CASE("static camera: mean per-pixel standard deviation over 60 frames")
{
    // test_taa と同じ配置を静止カメラで 60 フレーム描き、各フレームの最終出力（8 ビット）を読み戻す。
    // 画素ごとの標準偏差の平均を求めてログに書き、GetTolerance("taa_temporal_stability")（1/255）と比べる
}

// Q-TOON-04（記録だけ）
TEST_CASE("outline contrast with and without TAA is recorded")
{
    // test_toon と同じ配置を Anti-aliasing None と TAA で描き、アウトラインの画素と隣の肌の画素の輝度の差の平均を両方ログに書く。合否には使わない
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 許容値は `Tests/tolerances.json` に名前で置く（`taa_reprojection_pixels` 0.5、`taa_temporal_stability` 1/255）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_taa` を `--frames` で決まったフレーム数だけ描き、`--compare <候補>` で比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする。カメラは `--camera-motion` で 1 フレームごとに動かし、8 フレーム目を比べる（決めたこと 1） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. Halton が CPU の列と完全一致 | `JitterSequenceTests`: エンジンの列と、テストの中で整数の割り算から求めた Halton 列を 24 フレーム分すべて比べる | `Build/test-log.txt` の doctest の結果 |
| 3. 再投影位置の誤差 ≤ 0.5 画素 | `TaaReprojectionTests`（doctest の GPU のテスト。D-TST-11）: 目印のあるシーンでカメラを既知の量だけ動かし、TAA と同じ関数で求めた履歴の位置を読み戻して、CPU でジッタを除いた前のフレームの行列から求めた位置と比べる | `Build/test-log.txt` の目印ごとの誤差と doctest の結果 |
| 4. 時間安定性（暫定 ≤ 1/255） | `TaaReprojectionTests` の静止カメラの 60 フレーム。画素ごとの標準偏差の平均を記録する。入らないときの扱いは決めたこと 3（別の行 `L1 taa-stability` で FAIL のまま、状態は「実装済み・未検証」） | `Build/test-log.txt` の測定値。[実装で確定すること](../../仕様書/実装で確定すること.md) の行に測った値を足す（記録） |
| （16 の注、Q-TOON-04）アウトラインのにじみ | アウトラインのパスは深度と MV を書く（D-RND-10。FR-TOON-04 で作ったもの）。Anti-aliasing の None と TAA で `test_toon` と同じ配置を描き、アウトラインの画素のコントラストを測って記録する（暫定。最後の人の確認で決める） | `Build/test-log.txt` の測定値 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: 前のテストシーン（03、06〜09 のテストシーン）のカメラは Anti-aliasing を None にして保存し、候補画像を変えない | `Build/test-results.txt` の L2 の行（前のシーンが候補のまま PASS） |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11。`--count-allocations`） | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01。Motion Vectors、`FrameConstants`、`RenderView`）
- MToon のシェーディング（FR-TOON-02。トゥーンの MV）、トゥーンのアウトライン（FR-TOON-04。深度と MV を書く。D-RND-10）、アニメーション中のスキニング実行（FR-ANIM-03。前フレームの頂点。Q-ANIM-05）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。D-PP-01 の順）、Exposure（自動・物理カメラ）（FR-PP-03。計測のパスの位置と前のフレームの露出）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- Halton の値を `float` にしたときの完全一致: エンジンとテストが同じ式（`double` で求めて `float` に変える）なら一致する。エンジンを `float` の計算にすると基数 3 で 1 ulp ずれうるので、エンジンも `double` で求めて変える。
- 混ぜる割合、双三次の引き方、最も手前の深度の MV を使うかどうかは、URP の TAA（`TemporalAA.hlsl`）の既定に合わせる。確かめた URP の版とファイルをコメントに書く。
- Scene Color はプリエクスポージャ済み（FR-PP-03）なので、履歴に前のフレームの露出との比を掛けてから混ぜる。比を掛けないと、露出が動いたときに履歴が明るさの段差を残す。
- Exposure の計測のパスが `PostProcessPass` の中にあるか外にあるか（09 の FR-PP-01、FR-PP-03 の作り）。中にあるときは、`PostProcessPass` に「計測のあと、Depth of Field の前」に TAA を差し込む入口を足す。
- 時間安定性を測る画像は、1/255 の単位に合わせて最終出力（8 ビット）にする。
- `TemporalHistory` をビューごとに持つとき、Scene View を複数開いても履歴が混ざらないこと（`viewId` ごとに 1 つ）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- トゥーンのアウトラインのパスは、深度とモーションベクトルを書く（D-RND-10。12_描画 のパス表は書き換えてある）。
- Halton 列は基数 2 と 3 の先頭 8 点を繰り返す。
- 画像テストと再投影のテストのシーンは、細い線と高いコントラストの縁を持つ `test_taa` をテストシーンの一覧（FR-TST-04）に足し、受け入れ条件 1、3、4 で使う。中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。
- TAA の有効・無効は、URP と同じくカメラの Anti-aliasing（None / TAA）で選ぶ。既定は TAA。25_Inspector の Camera に先に足す（仕様書の変更）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: 画像テストではカメラを動かす。Runtime.exe に起動の引数 `--camera-motion <x>,<y>,<z>`（1 フレームあたりのカメラの移動。m、ワールド座標）を足し、毎フレームの更新の始めに描くカメラの Transform に足す。`test_taa` は、マニフェストの項目の `args` に `--frames 8 --camera-motion 0.01,0,0` を書き（ジッタの 1 周。FR-ANIM-02 の決めたこと 3）、8 フレーム目の出力を比べる。移動の量は暫定で、候補を見て最後の人の確認で決める。Motion Blur の Camera Only（FR-PP-05）も同じ引数を使う。引数の名前は、作るときに 40_検証 §2 の起動の引数の注に足す。理由: シーンのファイルに描画と関係の無い動きを書かずに済み、回転を足すときも `--camera-rotation` のような引数を同じ場所に足すだけで済む。
2. 自己解決（D-PH-31）: Scene View の描画には TAA を掛けない（Anti-aliasing は None、ジッタも掛けない）。Scene View のカメラの設定の構造体（FR-SV-03 のエディタのカメラ）に `anti_aliasing` の欄を 1 つ置き、既定を None にして `RenderView::anti_aliasing` に写す。URP の Scene View の扱いは、作るときに URP のソースで確かめてコメントに出典を書き、違えばこの既定値だけを変える。理由: グリッド、ギズモ、ピッキング（FR-SV-04）の ID バッファがジッタで揺れず、合わせるときも既定値 1 つで済む。
3. 自己解決（D-PH-31）: 暫定値の行は暫定値で判定して進める（[40_検証](../../仕様書/品質/40_検証.md) の暫定値の表の注）ので、`TaaReprojectionTests` の時間安定性は `CHECK`（暫定値 ≤ 1/255 は `tolerances.json` の名前付きの行から読む）のまま残し、測った値を `Build/test-log.txt` に書く。扱いは FR-RND-01 の決めたこと 5 と同じで、`RunTests.bat` ではこのテストだけを別の行（`L1 taa-stability`）に分けて出し、入らなければその行は FAIL のまま、FR-RND-06 の状態を「実装済み・未検証」にして測った値を補足に書く。ほかの要件はその行を除いた行で判断して先へ進む（テストの削除・skip、許容値の書き換えはしない。[development-rules](../../development-rules.md) §2.2）。最後の人の確認で利用者が値を決める。理由: 失敗を隠さずに見せ続けられ、値が決まったら `tolerances.json` の 1 行を変えるだけで済む。
