# FR-GI-07-SER SER によるトレースの並べ替え

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2、§3.3）、D-ENG-04、D-GI-08、D-GI-12、D-ENG-52、D-TST-09、D-ENG-57、U-03、U-09、[40_検証](../../仕様書/品質/40_検証.md) §3.5、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13、[coding-style](../../rules/coding-style.md) から作った。任意で、完成の定義に入らない（U-09）。SER が使える環境でのみ作り、判定する。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。DXR の判定は「DXR 基盤とレイクエリ影」（FR-GI-01）の `RenderHardwareInterface/RaytracingSupport.h` に足し、Trace のパスは「SCGI のキャッシュ本体」（FR-GI-03）の `SurfaceCache::RecordTrace`（`SurfaceCacheTrace` のパス。impl/13 の時点のコード）を変える。2 つの版の比較と GPU フレーム時間の比は、「Enhanced Barriers への切替」（FR-RG-07）の `--compare-variants`、`--pass-timings`（FR-DBG-03 で作ったもの）、`variant_frame_time_ratio` を使う。

### 受け入れ条件（仕様書のまま）

SER は「SER が使える環境でのみ」判定する（U-09）。使えない環境ではスキップ。01 の「PIX で前後を記録する」は、自前の計測での判定に替える（U-03-3）。SER が使える環境でだけ、(a) SER あり / なしの画像が、画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）の範囲内、(b) GPU フレーム時間（`test_sponza`、1080p。[40_検証.md](../../仕様書/品質/40_検証.md) §3.5 の測り方）で、SER ありが SER なしの ≤ 105%。105% は暫定値（案）で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。開発機（基準機の RTX Spark N1X。D-ENV-13）で SER が使えるかは、実装中に `CheckFeatureSupport` で確かめて記録する（同上）。SER の並べ替えがレイ生成シェーダでしか使えないときは、SER あり版だけ Trace を `DispatchRays` で書き、SER なし版（compute の `RayQuery`）と比べる（D-GI-12）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/RaytracingSupport.h/.cpp`（FR-GI-01 で作ったもの。足す） | `SupportsShaderExecutionReordering()`、`ShaderExecutionReorderingSupport` | `CheckFeatureSupport` で SM 6.9 と SER が使えるかと、並べ替えが compute（`RayQuery`）で使えるか、レイ生成シェーダだけかを返す（`None` / `RayGenerationOnly` / `Compute`）。起動ログと `--print-environment`（NFR-01）に 1 行書く |
| RenderHardwareInterface | `RenderHardwareInterface/ShaderCompiler.h/.cpp`（足す） | `ShaderStage::RayGeneration`、SM 6.9 のターゲット | `lib_6_9`（レイ生成のライブラリ）と `cs_6_9` でコンパイルできるようにする。SM 6.9 を DXC が出せないときは、SER あり版のシェーダだけをコンパイルせず、使えない扱いにする |
| RenderHardwareInterface | `RenderHardwareInterface/RaytracingPipeline.h/.cpp` | `SDEngine::RenderHardwareInterface::RaytracingPipeline`、`ShaderTable` | `DispatchRays` が要るとき（`RayGenerationOnly`）だけ使う。レイ生成 1 つ、ミス 1 つの最小の State Object と、シェーダテーブル。ヒットはインラインで扱わず、SER の `HitObject` で取る |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `DispatchRays()`、`SetPipelineState1()` | — |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCache.h/.cpp`（`SurfaceCache::RecordTrace`。impl/13 の時点のコード。FR-GI-03 で作ったもの。変える） | `SurfaceCacheTraceMode`（`RayQuery = 0`、`ShaderExecutionReordering = 1`） | 既定は `RayQuery`（今のまま）。`ShaderExecutionReordering` は使える環境でだけ選べ、使えなければ `RayQuery` に戻してログに書く。読み書きの宣言は 2 つの版で同じ（キューも同じ `Compute`。FR-GI-07） |
| シェーダ | `Runtime/Shaders/SurfaceCache/TraceCommon.hlsli` | `ShadePatchHit()`、`WritePatchRadiance()` | 当たった先のシェーディングと結果の書き込みを、2 つの版で共有する（画像の差を並べ替えだけにする）。今の `Trace.hlsl` から切り出す |
| シェーダ | `Runtime/Shaders/SurfaceCache/TraceSer.hlsl` | `CSMain` または `RayGenMain` | `HitObject::TraceRay` → `ReorderThread(hit, 当たった先のマテリアルの番号, 2 bit)` → `ShadePatchHit()`。並べ替えのキーは当たった先のマテリアルの番号（決めたこと 3）。レイ生成シェーダでしか使えないときは `RayGenMain` で書く（D-GI-12。置き場所は D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（`ApplyVariantSetting`）、`App/GraphicsContext.cpp`、`App/HeadlessRun.cpp`、`TestScenes.h/.cpp`、`VariantComparison.cpp`（足す。`--barrier-mode` と同じ道。D-PH-53） | — | `--surface-cache-trace <ray-query\|ser>`（既定 `ray-query`）を足し、`--compare-variants surface-cache-trace=ray-query,ser`（FR-RG-07）の設定として `ApplyVariantSetting` に登録する。SER が使えないときに `ser` を選んだら、終了コード 5 で理由を出す（SKIP。D-ENG-57）。引数の名前は、実装者が報告し、進める役が `main` で [40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に足す（D-PH-62） |
| テスト | `Tests/Runtime.Tests/RenderHardwareInterface/SerSupportTests.cpp` | — | `CheckFeatureSupport` の結果から `ShaderExecutionReorderingSupport` を決める関数の表（CPU。与えた値） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheTraceModeTests.cpp` | — | 使えない環境で `ShaderExecutionReordering` を選ぶと `RayQuery` に戻ること、2 つの版で Trace の読み書きの宣言が同じこと（CPU。デバイス無しのグラフ） |
| テスト | `Tests/RunTests.bat`（変える）、`Tools/Test-FrameTimeRatio.ps1` | — | L2 に 1 行: `L2 ser-variants`（`--scene test_sponza --resolution 1920x1080 --compare-variants surface-cache-trace=ray-query,ser --debug-layer --gpu-validation`）。フレーム時間（`ser-frame-time`。`--frames 720 --pass-timings Build/perf/ser.json` と `Test-FrameTimeRatio.ps1`）は RunTests に入れず、まとまりの終わりに Release の Runtime.exe で専用のスクリプトとして回す（D-TST-24）。SER が使えないときは終了コード 5 で理由付きの SKIP（SKIP は合格に数えない。[40_検証](../../仕様書/品質/40_検証.md) §3.5） |

- Sponza は `Tools/GetSponza.ps1` で `Tests/Data/Sponza/` に取る。無いときは理由を付けて SKIP にする（D-TST-09）。

### 手順

1. `ShaderExecutionReorderingSupport` を決める関数と、`SerSupportTests` を作る（下の 1）。開発機で実際の値を確かめて報告し、進める役が `main` で [実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13 に書く（D-PH-62）。使えなければ、ここで報告して、この要件の状態を「実装済み・未検証」（SKIP）で止める（任意なので先へ進む）。
2. `Trace.hlsl` から `TraceCommon.hlsli` を切り出す。`test_cornell_box` と `test_sponza` の SCGI の画像テストが候補のまま通ることを確かめる（D-TST-12 の (1)）。
3. `SurfaceCacheTraceMode` と `SurfaceCacheTraceModeTests` を作る（下の 2）。
4. `TraceSer.hlsl` を作る。並べ替えが compute で使えれば `CSMain`、レイ生成シェーダだけなら `RaytracingPipeline` と `RayGenMain`（D-GI-12）。
5. `--surface-cache-trace` を足し、`RunTests.bat` に `L2 ser-variants` を足す。要件の動作検証は、Debug で、関係するプロジェクトのビルドと、受け入れ条件のテストだけを回す（D-PH-50）。全体の `RunTests.bat` と、Release でのフレーム時間（D-TST-24）は、まとまりの終わりに回す。比は報告する（D-PH-62）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderHardwareInterface/SerSupportTests.cpp
TEST_CASE("shader execution reordering support follows the reported shader model and tier")
{
    using namespace SDEngine::RenderHardwareInterface;
    CHECK(DecideSerSupport({.highest_shader_model = 0x68, .ser_tier = 0, .reorder_in_compute = false}) ==
          ShaderExecutionReorderingSupport::None);
    CHECK(DecideSerSupport({.highest_shader_model = 0x69, .ser_tier = 1, .reorder_in_compute = false}) ==
          ShaderExecutionReorderingSupport::RayGenerationOnly);
    CHECK(DecideSerSupport({.highest_shader_model = 0x69, .ser_tier = 1, .reorder_in_compute = true}) ==
          ShaderExecutionReorderingSupport::Compute);
}

// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheTraceModeTests.cpp
TEST_CASE("choosing SER without support falls back to ray query")
{
    using namespace SDEngine::RenderPipeline;
    const SurfaceCacheTraceMode mode = ResolveSurfaceCacheTraceMode(
        SurfaceCacheTraceMode::ShaderExecutionReordering, SDEngine::RenderHardwareInterface::ShaderExecutionReorderingSupport::None);
    CHECK(mode == SurfaceCacheTraceMode::RayQuery);
}

TEST_CASE("both trace modes declare the same reads and writes on the compute queue")
{
    // 2 つの版で Trace のパスを登録したデバイス無しのグラフのスナップショットを比べ、
    // Trace のパスの accesses（リソース名と R / W / RW）と queue が同じであることを確かめる
}
```

- `CheckFeatureSupport` の構造体と値の名前（`D3D12_FEATURE_DATA_*` の SER の欄）は、使う Agility SDK のヘッダで確かめ、`DecideSerSupport` の引数はそれを写した自前の構造体にする（公開ヘッダに `d3d12.h` を出さない）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| SER が使えるかの記録 | 起動ログ（`--print-environment`）の `ShaderExecutionReorderingSupport` の値を記録する | `Build/test-log.txt`、記録 |
| (a) SER あり / なしの画像が範囲内 | `L2 ser-variants`: 使える環境で、`test_sponza`、1080p を 2 つの版で 1 回の実行の中で描き、平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 を確かめる。使えなければ SKIP | `Build/test-results.txt` の行（PASS / FAIL / SKIP） |
| (b) GPU フレーム時間 ≤ 105%（暫定） | まとまりの終わりに、Release の Runtime.exe で `Test-FrameTimeRatio.ps1` を回す（§3.5 の測り方。`variant_frame_time_ratio`。D-TST-24）。比を報告する。使えないとき、基準機でないときは SKIP。105% は暫定値。置き場は `docs/仕様書/実装で確定すること.md`（D-DOC-126）。暫定の許容値での FAIL は記録し、まとまりはマージしてよい（D-TST-25） | `Build/perf/ser.json`、スクリプトの出力 |
| （補助）切り出しで SCGI の画像が変わらない | `test_cornell_box` と `test_sponza` の SCGI の画像テストが候補のまま通る（D-TST-12 の (1)） | `Build/test-results.txt` |
| （共通）Debug Layer | `--debug-layer --gpu-validation` でエラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- GI の Async Compute 実行（FR-GI-07）、SCGI のキャッシュ本体（FR-GI-03）、DXR 基盤とレイクエリ影（FR-GI-01）
- Enhanced Barriers への切替（FR-RG-07。`--compare-variants`、`--pass-timings`）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 実装で確かめること

- 開発機で SM 6.9 の SER が使えるか、使えるなら compute で並べ替えられるか（`RayGenerationOnly` なら D-GI-12 のとおり `DispatchRays` で書く）。
- `ReorderThread` のキューの影響（コンピュートのキューで `DispatchRays` を出したとき、Async Compute の重なり（FR-RG-08）が変わるか。値を記録する）。
- DXC の版が SM 6.9 を出せるか（[libraries](../../rules/libraries.md) の版と、上げるときの手順）。

### 決めたこと（2026-11-22）

1. SM 6.9 の SER の並べ替えがレイ生成シェーダでしか使えないときは、SER あり版だけ Trace を `DispatchRays` で書く。SER なし版は compute の `RayQuery` のままにし、画像と GPU フレーム時間を比べる（D-GI-12）。
2. SER によるトレースの並べ替えを作る（D-PH-22、D-GI-12）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: 並べ替えのキーは、当たった先のマテリアルの番号（外れたレイは空の番号）にし、キーの計算は `TraceSer.hlsl` の 1 つの関数 `MakeReorderKey()` に置く。理由: シェーディングの分岐がマテリアルで決まるので効きが見込め、測ったあとに別のキー（パッチの向きなど）を試すときもこの関数だけを変えれば済む。
4. 自己解決（D-PH-31）: 当たった先のシェーディングと結果の書き込みは `TraceCommon.hlsli` に切り出して 2 つの版で共有し、SER の版で違うのは「トレース → 並べ替え → 共有の関数」の流れだけにする。理由: (a) の画像の差が並べ替えだけから出るようにでき、シェーディングを直すときも 1 か所で済む。
5. 自己解決（D-PH-31）: SER が使えない環境では、`--surface-cache-trace ser` を終了コード 5（描くのに要るものが無い。D-ENG-57）にし、`RunTests.bat` の 2 行は理由付きの SKIP にする。理由: 決まっている終了コードと SKIP の数え方（§3.5）のままで、使えない理由が結果の行に残る。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

6. GPU フレーム時間は、新しい引数を作らず、「パスごとの GPU 時間」（FR-DBG-03）で作った `--pass-timings <出力>` で測る（NFR-07 の決めたこと 5）。`--compare-variants` と一緒に渡すと、設定ごとの `frame_ms`（最初の 120 フレームを捨てた残りの平均。§3.5 の測り方では `--frames 720`）と比を同じ JSON に書く。理由: GPU フレーム時間を測る引数を 1 つにそろえる（FR-RG-07 の決めたこと 6）。
