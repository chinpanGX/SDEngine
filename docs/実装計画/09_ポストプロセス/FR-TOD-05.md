# FR-TOD-05 昼夜の明るさへの自動露出の追従

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2、D-TOD-03、D-PP-04、Q-TOD-07）、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) の FR-PP-03、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_time_of_day_exposure`、[実装で確定すること](../../仕様書/実装で確定すること.md)（自動露出の収束）、D-TST-09、D-TST-11、D-ENG-59、D-PH-23 の (3) から作った。名前は 08 の作業の計画（`Scene::TimeOfDay`、`TimeOfDaySystem`、`test_time_of_day_<時刻>`、`ResolveSunLight`）と、このまとまりの FR-PP-03（`ExposureState`、`ComputeTargetEv`、`auto_exposure_convergence`、`MakeUniformLuminanceScene` と同じ `Tests/Runtime.Tests/Common/` の置き場）、01 の作業の計画（`ChildProcess.h`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 時刻を昼（0.5）と夜（0.0）に固定し、60 フレーム進めたあとに読み戻した EV が、CPU で求めた期待の EV と ±0.1 EV 以内。
2. 昼の EV が夜より大きい。
3. 値は「Exposure（自動・物理カメラ）」（FR-PP-03）と同じにする。暫定値（案）で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス

新しい描画のクラスは作らない見込み。露出は Time Of Day が回した太陽の明るさに従う（D-TOD-03）。追従しないときに直す。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`、`main.cpp`（足す） | `--report-exposure <JSON のパス>` | ヘッドレス実行（`--scene`）の最後のフレームのあとに、メインのビューの `ExposureState`（FR-PP-03）を読み戻した EV と、最後のフレームの Scene Color から CPU で数えたヒストグラムの度数と、Exposure の設定を JSON に書く。テストの exe から ECS と描画データの取り出し（`RenderExtractSystem` は Runtime.exe の中。FR-ECS-04）を通して描く方法は「確認したいこと」の 1。下の表とテストコードは案で書いた |
| テスト | `Tests/Runtime.Tests/RenderPipeline/TimeOfDayExposureTests.cpp` | — | 受け入れ条件 1、2。Runtime.exe を子プロセス（`ChildProcess.h`）で昼と夜のシーンについて 60 フレームずつ走らせ、JSON の EV と、度数から `ComputeTargetEv`（FR-PP-03）で求めた期待の EV を比べる |
| テスト | `Tests/Runtime.Tests/Common/ExposureReport.h/.cpp` | `SDEngine::Tests::LoadExposureReport(path)` | `--report-exposure` の JSON を読む |
| テストシーン | `Tests/Scenes/test_time_of_day_exposure_000.scene`、`_050.scene`、Global Volume の `.volumeprofile`（D-TST-09、D-ENG-59） | — | `test_time_of_day_000` と `_050`（FR-TOD-03）を写し、Global Volume に Automatic Histogram の Exposure を入れたもの（`test_time_of_day` の候補画像は変えない）。Limit Min / Max は既定値のまま。時刻は固定し、再生しない（Q-TOD-07）。テストシーンの一覧（FR-TST-04）に足す |

- 許容値は FR-PP-03 と同じ `Tests/tolerances.json` の `auto_exposure_convergence`（60 フレーム、0.1 EV）を読む。この要件で新しい項目を作らない。
- フレームの経過時間は FR-PP-03 の「確認したいこと」の 6 の答えに従う（ヘッドレス実行で 60 フレームの結果が毎回同じになること）。
- 夜の EV が Limit Min に当たったら、そのことを記録する（D-PH-23 の (3)）。

### 手順

1. 2 つのテストシーンを作り、`Runtime.exe --scene test_time_of_day_exposure_050 --frames 60 --capture Build/<一時の PNG>` で描けることを確かめる。テストシーンの一覧（FR-TST-04 の表と 40_検証 §3.8 の `test_time_of_day_exposure` の行）と中身が合っていることを確かめる。
2. `--report-exposure` を足す（「確認したいこと」の 1 の答えが別の形なら、それに替える）。
3. `TimeOfDayExposureTests` を書く。テストを先に書き、空のスタブ（JSON を読めない）で失敗することを確かめる。
4. 昼と夜で測った EV、期待の EV、Limit Min に当たったかを `Build/test-log.txt` に書き、[実装で確定すること](../../仕様書/実装で確定すること.md) への記録として報告する（仕様書への記録は進める役。D-PH-21）。
5. 追従しない（昼と夜で EV が変わらない、期待値に寄らない）ときは、露出が太陽の明るさに従う経路（`TimeOfDaySystem` → Directional Light → 空と環境光 → Scene Color → ヒストグラム）のどこで切れているかを調べて直す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/TimeOfDayExposureTests.cpp（受け入れ条件 1、2。D-TST-11）
TEST_CASE("automatic exposure follows the day and night brightness of the time of day")
{
    const AutoExposureTolerance tolerance = GetAutoExposureTolerance("auto_exposure_convergence");  // FR-PP-03 と同じ項目
    const ExposureReport day = RunSceneAndReportExposure("test_time_of_day_exposure_050", tolerance.frames);
    const ExposureReport night = RunSceneAndReportExposure("test_time_of_day_exposure_000", tolerance.frames);

    for (const ExposureReport& report : {day, night})
    {
        const float expected_ev = ComputeTargetEv(report.cpu_histogram, report.settings);
        LogInfo("{}: gpu {:.4f} EV, expected {:.4f} EV, at limit min: {}", report.scene, report.gpu_ev, expected_ev,
                report.gpu_ev <= report.settings.limit_min);  // D-PH-23 (3): 当たったら記録する
        CHECK(std::abs(report.gpu_ev - expected_ev) <= tolerance.ev);   // 受け入れ条件 1
    }
    CHECK(day.gpu_ev > night.gpu_ev);                                     // 受け入れ条件 2
}
```

- `RunSceneAndReportExposure` は、`Runtime.exe --scene <名前> --frames <N> --report-exposure <Build の下の一時の JSON> --debug-layer --gpu-validation` を子プロセスで走らせ、終了コード 0 を確かめてから `LoadExposureReport` で読む。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 昼と夜で EV が期待値と ±0.1 EV | `TimeOfDayExposureTests`（doctest の GPU のテスト。D-TST-11。時刻は固定し、再生しない。Q-TOD-07）。夜の EV が Limit に当たったら、そのことも記録する | `Build/test-log.txt` の測定値と結果。[実装で確定すること](../../仕様書/実装で確定すること.md) への記録 |
| 2. 昼の EV > 夜の EV | 同上 | 同上 |
| 3. FR-PP-03 と同じ値 | 許容値を `Tests/tolerances.json` の同じ項目（`auto_exposure_convergence`）から読む（FR-TST-05）。この要件で項目を足していないことを、`tolerances.json` の差分で確かめる | `Tests/tolerances.json` |
| （関連）前のシーンを変えない | `test_time_of_day_000`〜`_075` の候補画像が変わっていない（`RunTests.bat` の L2 の 4 行が今までどおり通る） | `Build/test-results.txt` |
| （規約）Debug Layer 0（NFR-02） | 子プロセスの Runtime.exe の終了コード 0（`--debug-layer`）と `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Exposure（自動・物理カメラ）（FR-PP-03）
- 太陽の向きへの空・影・環境光の追従（FR-TOD-03）、時刻による太陽の向きの決定（FR-TOD-02）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、許容値と golden の変更履歴（FR-TST-05）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- 夜（0.0）の Scene Color が、自動露出の EV の範囲（HDRP の既定の Limit Min）より暗いか。暗ければ、EV は Limit Min に張り付き、期待の EV（CPU）も同じ Limit で切った値になるので、受け入れ条件 1 は満たせるが、昼夜の差は Limit で決まる（記録する。D-PH-23 の (3)）。
- 環境キューブ（FR-RND-05）は 1 フレームに 1 面ずつ作り直すので、時刻を固定したシーンでも最初の 6 フレームは環境光が変わる。60 フレームの中で収まっていることをログで確かめる。

### 確認したいこと

1. テストの exe から、シーンのファイルを ECS のシステム（`TimeOfDaySystem`）と描画データの取り出し（`RenderExtractSystem`。FR-ECS-04 で Runtime.exe の中に置いた）を通して描く方法。FR-PP-03 の `AutoExposureTests` は `RenderScene` を C++ で組めるが、この要件は Time Of Day が太陽を回した結果を使うので、ECS を通す必要がある。案: 上の表のとおり、Runtime.exe に `--report-exposure <JSON>` を足し、テストは子プロセス（`ChildProcess.h`）で走らせて JSON を読む（ライブラリの分け方を変えない）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- テストのシーンは、`test_time_of_day` を写したシーンに Automatic Histogram の Exposure を入れた `test_time_of_day_exposure` を、テストシーンの一覧（FR-TST-04）に足す。40_検証 §3.8 に書く（仕様書の変更）。
- 夜の EV が Limit Min に当たるときの扱いは、Limit Min / Max を既定値のままにして進め、当たったらそのことを記録し、最後の人の確認（[99](../99_人の確認.md)）で決める（D-PH-23。2026-11-22、利用者の決定）。
