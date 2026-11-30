# FR-DEMO-02 デモ v2（GI の時刻追従）

| 項目 | 内容 |
|---|---|
| まとまり | [14 デモv2](../14_デモv2.md) |
| 仕様書 | [42_デモ](../../仕様書/キャラクター/42_デモ.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[42_デモ](../../仕様書/キャラクター/42_デモ.md) §2）、[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md)（D-TST-04 の SCGI の行）、[40_検証](../../仕様書/品質/40_検証.md) §3.7、Q-TOD-07、Q-DEMO-02、D-GI-11、D-EDT-16、D-TST-11、D-ENG-57、D-ENG-59、[実装で確定すること](../../仕様書/実装で確定すること.md)、[coding-style](../../rules/coding-style.md) から作った。デモのシーンと起動の引数は「デモ v1（屋外の時刻進行）」（FR-DEMO-01）の `Assets/Scenes/demo_outdoor.scene`、`Runtime/Runtime/CommandLine.h/.cpp`（`--play`、`--day-length`、`--fixed-delta`、`--frame-stats`）、パストレーサは「リファレンス・パストレーサ」（FR-GI-02）の `PathTracer` と `--path-tracer`、`--spp`、`--seed`、比べ方は「SCGI の Resolve とライティング合成」（FR-GI-04）の `SurfaceCacheAccuracyTests`（Resolve の出力にアルベド / π を掛けて放射輝度にそろえ、パストレーサの間接拡散のみの候補と比べる。相対平均差は FR-GI-02 で `Core/ImageCompare` に足す関数）、オーバーライドは「SCGI オーバーライドの項目」（FR-GI-05）の Surface Cache Global Illumination（Temporal Smoothing を持つ）に合わせた。

### 受け入れ条件（仕様書のまま）

時刻 4 パターン（0.0 / 0.25 / 0.5 / 0.75）のそれぞれで時刻を固定し（Q-TOD-07）、

1. SCGI の間接光が、パストレーサの間接拡散のみの画像と相対平均誤差 ≤ 15%。
2. 静止カメラ 60 フレームの時間安定性 ≤ 2%（どちらも D-TST-04 の既存の行。時間安定性は FR-GI-04 に従う）。

15% は Cornell Box で決めた値なので、屋外と夜（0.0）で守れるかは測る。暫定値（案）で進め、測った値を記録し、夜を除くかを含めて、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。目視（L3）は FR-DEMO-01 と同じ通し再生 1 回で兼ね、別の目視を足さない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 資材 | `Assets/Scenes/demo_outdoor.scene`（FR-DEMO-01 で作ったもの。変える） | — | Global Volume の Profile に Surface Cache Global Illumination オーバーライドを足し、Render Pipeline Asset の Renderer Features の Surface Cache GI を有効にする。Temporal Smoothing をデモ用の値にする（Q-DEMO-02。決めたこと 6）。比べるときのカメラは、シーンに保存したメインカメラの位置と向き（再生しないので Orbit Camera は動かない。決めたことの 2） |
| 資材 | デモの Volume Profile（`Assets/Scenes/demo_outdoor.volumeprofile`。FR-DEMO-01 で作ったもの。変える） | — | 上のオーバーライドを持つ |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（FR-DEMO-01 で作ったもの。足す） | `--time-of-day <0〜1>` | すべての `TimeOfDay`（FR-TOD-01）の時刻をその値に固定し、再生しても進めない（Q-TOD-07 の「時刻を固定」）。パストレーサの候補を作るときと、テストの両方で使う。[40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に足す名前は、実装者が報告し、進める役が `main` で仕様書に足す（D-PH-62。決めたこと 4） |
| Scene | `Scene/TimeOfDaySystem.h/.cpp`（時刻による太陽の向きの決定 FR-TOD-02 で作ったもの。足す） | `SetFixedTimeOfDay()` | 固定の時刻を持つと、時刻を進める処理を飛ばす（太陽の向き、空、影、環境光は固定の時刻から決まる。FR-TOD-02、FR-TOD-03） |
| Asset | `Asset/ImageManifest.h/.cpp`（FR-TST-01 で作ったもの。足す） | `ImageManifestEntry::kind` | `"kind"` を読み書きする。無い項目は今までどおりの画像テスト（決めたこと 5） |
| テスト | `Tests/Get-ImageRun.ps1`（変える） | — | `-List` で `"kind": "reference"` の項目を出さない（L2 で描き直さない。決めたこと 5） |
| 画像 | `Tests/Images/demo_outdoor_pt_000.png`、`_025`、`_050`、`_075`（と `manifest.json` の項目） | — | パストレーサの間接拡散のみの正解画像。`Runtime.exe --scene Assets/Scenes/demo_outdoor.scene --time-of-day <時刻> --path-tracer indirect-diffuse --spp 4096 --seed 1 --resolution 960x540` で描き、候補として保存する（U-03-4。承認は最後の人の確認）。空と太陽を光源にする（D-GI-11）。マニフェストの項目は `"kind": "reference"`（L2 で描き直さず、テストが読むだけの画像。決めたこと 5）と、作った引数を `args` に持つ |
| テスト | `Tests/Runtime.Tests/Demo/DemoGiTests.cpp` | — | 時刻 4 パターンのそれぞれで、デモのシーンを固定のカメラで 960 × 540 で描き（doctest の GPU のテスト。D-TST-11）、(1) SCGI の間接光と正解画像の相対平均誤差、(2) 静止カメラ 60 フレームの時間安定性を求めて記録し、判定する。比べ方は `SurfaceCacheAccuracyTests` の関数を共有する（決めたこと 7） |
| テスト | `Tests/Runtime.Tests/Common/SurfaceCacheMeasurements.h/.cpp` | `MeasureIndirectDiffuseError()`、`MeasureTemporalStability()` | FR-GI-04 の `SurfaceCacheAccuracyTests` の中の測り方を、この 2 つの関数に切り出して共有する（FR-GI-04 のテストも同じ関数を呼ぶように直す） |
| テスト | `Tests/Runtime.Tests/Scene/FixedTimeOfDayTests.cpp` | — | `--time-of-day` の解析（0〜1 の外は引数の誤りで終了コード 2。D-ENG-57）と、固定した時刻が再生で進まないこと（CPU） |
| テスト | `Tests/RunTests.bat`（変える） | — | `L1 demo-gi` の行（`DemoGiTests` を、ほかの L1 と別の行で回し、時刻ごとの 2 つの値を結果の行に書く。決めたこと 3） |

- 相対平均誤差と時間安定性の式は、D-TST-04 の SCGI の行（相対平均誤差、画素ごとの標準偏差の平均（相対））のまま。許容値は `Tests/tolerances.json` の SCGI の 2 行を読む（値を直書きしない）。

### 手順

1. `--time-of-day` と `SetFixedTimeOfDay` を作る。テストを先に書く（下の 1）。
2. `SurfaceCacheMeasurements` を FR-GI-04 のテストから切り出し、FR-GI-04 のテストが同じ値で通ることを確かめる。
3. デモのシーンと Profile に Surface Cache Global Illumination を足し、Renderer Features を有効にする。FR-DEMO-01 の `L2 demo run` の行が通ることを確かめる（NaN と Inf が 0）。
4. 時刻 4 パターンのパストレーサの正解画像を作り、`manifest.json` に `"kind": "reference"` の項目として足す。`ImageManifest`（FR-TST-01）に `kind` を足し、`Tests/Get-ImageRun.ps1 -List`（L2 の一覧）が `reference` を出さないようにする（決めたこと 5）。
5. `DemoGiTests` を書き（下の 2）、`L1 demo-gi` の行を足して回す。4 パターンの値を記録する。
6. 時間安定性が 2% を超える時刻があれば、Temporal Smoothing を決めたこと 6 の手順で上げて測り直し、値と結果を記録する。
7. 値を、まとまりの表の補足に記録し、[実装で確定すること](../../仕様書/実装で確定すること.md) の行（デモ v2 のパストレーサとの差と時間安定性）に書く値と日付を報告する。仕様書は実装者が書き換えず、進める役が `main` で書く（D-PH-62）。15% を守れない時刻があっても止まらない（夜を除くかは最後の人の確認で決める）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/FixedTimeOfDayTests.cpp
TEST_CASE("time of day argument fixes the time and playing does not advance it")
{
    using namespace SDEngine;
    const auto options = ParseCommandLine({"--scene", "a.scene", "--time-of-day", "0.25", "--play"});
    REQUIRE(options.has_value());
    CHECK(options->fixed_time_of_day == doctest::Approx(0.25f));

    Scene::Scene scene = Tests::MakeSceneWithTimeOfDay({.time = 0.6f, .day_length = 60.0f});
    Scene::SetFixedTimeOfDay(scene, 0.25f);
    Tests::RunPlayingFrames(scene, 120, 1.0f / 30.0f);
    CHECK(Tests::GetTimeOfDay(scene).time == doctest::Approx(0.25f));
}

TEST_CASE("time of day argument outside 0 to 1 is an argument error")
{
    CHECK_FALSE(SDEngine::ParseCommandLine({"--time-of-day", "1.5"}).has_value());
}

// Tests/Runtime.Tests/Demo/DemoGiTests.cpp
TEST_CASE("demo scene indirect light follows each fixed time of day")
{
    using namespace SDEngine;
    const Tests::Tolerances tolerances = Tests::LoadTolerances();
    for (const auto& [time, reference] : {std::pair{0.0f, "demo_outdoor_pt_000"}, std::pair{0.25f, "demo_outdoor_pt_025"},
                                          std::pair{0.5f, "demo_outdoor_pt_050"}, std::pair{0.75f, "demo_outdoor_pt_075"}})
    {
        CAPTURE(time);
        Tests::HeadlessRenderer renderer({.scene = "Assets/Scenes/demo_outdoor.scene", .width = 960, .height = 540,
                                          .fixed_time_of_day = time});
        const double error = Tests::MeasureIndirectDiffuseError(renderer, Tests::LoadReferenceImage(reference));
        const double stability = Tests::MeasureTemporalStability(renderer, 60);
        MESSAGE("demo-gi time=" << time << " relative_mean_error=" << error << " temporal_stability=" << stability);
        CHECK(error <= tolerances.surface_cache_relative_mean_error);    // 15%（暫定）
        CHECK(stability <= tolerances.surface_cache_temporal_stability);  // 2%
    }
}
```

- `Tests::HeadlessRenderer`、`LoadReferenceImage`、`LoadTolerances` は、FR-GI-04 と FR-RND-01 の GPU のテストで使っている共有の部品に合わせる（無いものだけ `Tests/Runtime.Tests/Common/` に足す）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. パストレーサとの相対平均誤差 ≤ 15%（4 パターン） | `DemoGiTests`（`L1 demo-gi` の行）: 時刻を固定してデモのシーンを描き、パストレーサの正解画像（`--path-tracer indirect-diffuse --spp 4096 --seed 1`。D-EDT-16）と比べる。4 パターンの値を記録し、判定する | `Build/test-results.txt` の `L1 demo-gi` の行と、`Build/test-log.txt` の 4 行の値 |
| 2. 時間安定性 ≤ 2%（4 パターン） | 同じテストで、静止カメラで 60 フレーム描き、画素ごとの標準偏差の平均（相対）を求める | 同上 |
| 夜（0.0）と屋外で 15% が守れるか | 1 の値を [実装で確定すること](../../仕様書/実装で確定すること.md) の行に沿って記録する（書くのは進める役。D-PH-62）。守れなくても止まらず、`L1 demo-gi` の行は FAIL のまま、状態を「実装済み・未検証」にして値と日付を補足に書き、最後の人の確認で決める（決めたこと 8）。暫定の許容値で FAIL が残っても、値と日付を記録すれば、まとまりはマージしてよい（D-TST-25） | 記録した値 |
| （補助）デモの通し再生が壊れない | FR-DEMO-01 の `L2 demo run`（NaN と Inf が 0、平均輝度の条件） | `Build/test-results.txt` |
| L3（通し再生の目視） | FR-DEMO-01 と同じ 1 回（[99_人の確認](../99_人の確認.md)） | — |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11）は、RunTests に入れず、まとまりの終わりに Release の exe で専用のスクリプトで判定する（D-TST-24） | `Build/test-log.txt`、専用のスクリプトの出力 |

### 先に要るもの

- デモ v1（屋外の時刻進行）（FR-DEMO-01）
- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）、SCGI オーバーライドの項目（FR-GI-05）
- リファレンス・パストレーサ（FR-GI-02。空と太陽を光源として扱う。D-GI-11）
- スキニングメッシュの BLAS 更新（FR-GI-06。キャラクターが GI に入るため）
- Time Of Day コンポーネント（FR-TOD-01）、時刻による太陽の向きの決定（FR-TOD-02。`TimeOfDaySystem`）

### 実装で確かめること

- 960 × 540、4096 spp の屋外のパストレーサの画像 1 枚にかかる時間（候補を作るのは 1 回だけ。時間を記録する）。夜（0.0）で 4096 spp の雑音が残るか（残るときは spp を変えず、記録だけする）。
- 夜（0.0）の SCGI の間接光が小さい値のとき、相対平均誤差の分母が小さくなって値が跳ねないか（式は D-TST-04 のまま。値を記録する）。
- キャラクターの姿勢（`--time-of-day` で再生しないので、シーンに保存した姿勢）がパストレーサと SCGI で同じか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. パストレーサは、大気散乱の空と太陽を光源として扱う（D-GI-11 で決定記録に入った。作るのは FR-GI-02）。
2. 時刻 4 パターンの画像は、デモのシーンを、固定のカメラ位置（シーンに保存したメインカメラ）で描いて比べる。デモの見た目に近い条件で測れる。
3. パストレーサの正解画像は、FR-GI-02 と同じ 4096 spp で描く。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 時刻の固定は、起動の引数 `--time-of-day <0〜1>`（すべての Time Of Day の時刻を固定し、再生しても進めない）で行い、テストでは同じ関数 `SetFixedTimeOfDay()` を呼ぶ。シーンのファイルを時刻ごとに分けない。理由: デモのシーンを 1 つのまま 4 パターンを描け、ほかの時刻を足すときも値を変えるだけで済む。
5. 自己解決（D-PH-31）: パストレーサの正解画像は `Tests/Images/` に置き、マニフェストの項目に `"kind": "reference"`（L2 で描き直さず、テストが読むだけ）と作った引数（`args`）を持たせる。`kind` の無い項目は今までどおりの画像テスト。理由: マニフェストと画像の 1 対 1 のテスト（FR-TST-01）を保ったまま、作り方が記録に残り、FR-GI-02 の正解画像も同じ形にそろえられる。
6. 自己解決（D-PH-31）: Temporal Smoothing は、まず FR-GI-05 の既定値のまま測り、時間安定性が 2% を超える時刻があれば 0.05 ずつ上げて（上限 0.95）測り直し、使った値と 4 パターンの結果を記録する。値はデモの Profile に置き、最後の人の確認（通し再生の目視で時刻の追従の遅れも見る）で決める。理由: Q-DEMO-02 の「デモ用に調整する」を測った値で進められ、決めた値を変えるときも Profile の 1 つの値で済む。
7. 自己解決（D-PH-31）: 描く大きさは、SCGI とパストレーサの両方で 960 × 540 にし、相対平均誤差と時間安定性の測り方は FR-GI-04 のテストから `SurfaceCacheMeasurements` に切り出して共有する。理由: 4096 spp の屋外の正解画像を作る時間を抑えつつ、Cornell Box と同じ式で比べられ、測り方を直すときも 1 か所で済む。
8. 自己解決（D-PH-31）: `DemoGiTests` は、ほかの L1 と別の行（`L1 demo-gi`）で回す。15% を守れない時刻があれば、許容値を変えずにその行を FAIL のままにし、この要件の状態を「実装済み・未検証」にして値を補足に書き、ほかの要件は先へ進む（06 の FR-RND-01 の決めたこと 5 と同じ扱い）。暫定の許容値で FAIL が残っても、値と日付を記録すれば、まとまりはマージしてよい（D-TST-25）。理由: テストの削除や許容値の書き換えをせずに止まらず進め、最後の人の確認で夜を除くかを決めたら、その行の扱いだけを変えれば済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

9. デモのシーンのキャラクターのエンティティの名前は、FR-DEMO-01 の決めたこと 9 の `Character` のまま変えない（この要件でシーンを変えるときも）。理由: FR-DEMO-01 の UI 自動化（`Animator: Character clip -> 1` を待つ）が、この要件のあとも同じ文字列で通る。
