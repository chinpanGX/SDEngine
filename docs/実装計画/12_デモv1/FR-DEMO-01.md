# FR-DEMO-01 デモ v1（屋外の時刻進行）

| 項目 | 内容 |
|---|---|
| まとまり | [12 デモv1](../12_デモv1.md) |
| 仕様書 | [42_デモ](../../仕様書/キャラクター/42_デモ.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[42_デモ](../../仕様書/キャラクター/42_デモ.md) §2 とその注）、[43_資材](../../仕様書/キャラクター/43_資材.md) §3.2（デモのシーンの組み方）、[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md)（Day Length と時刻の進み方）、[40_検証](../../仕様書/品質/40_検証.md)（§2 の起動の引数の注、§3.6、§3.7 の通し再生の健全性の行）、[実装で確定すること](../../仕様書/実装で確定すること.md)、D-SCOPE-09、Q-TOD-07、Q-DEMO-02、U-03、D-EDT-16、D-ENG-52、D-ENG-57、D-TST-09、D-ENG-59、D-ENG-37、[coding-style](../../rules/coding-style.md) から作った。起動の引数は FR-TST-01 の `CommandLineOptions`、許容値は FR-TST-05 の `Tests/tolerances.json`、時刻は「Time Of Day コンポーネント」（FR-TOD-01）の `TimeOfDay`（`time`、`day_length`）、再生中の操作は 11 の作業の計画（FR-PLAY-01〜03、FR-ANIM-04）、統合テストのシーンは FR-PLAY-01 の決めたこと 5、`--fixed-delta` の意味は FR-ANIM-03 の決めたこと 3 に合わせた。

### 受け入れ条件（仕様書のまま）

- (a) 通し再生（時刻 0 から 1。Day Length を短くした固定の経過時間で、ヘッドレス）の全フレームに NaN と Inf が無い。
- (b) 全フレームの平均輝度が 0 より大きく 1 より小さい。
- (c) 隣り合うフレームの平均輝度の差が ≤ 0.1（ちらつきの検出。暫定値（案）で進め、測った最大値を記録し、最後の人の確認で決める。[実装で確定すること](../../仕様書/実装で確定すること.md)）。
- (d) キャラクターのボーンの Transform が時間とともに変わる。
- (e) 時刻 4 パターン（0.0 / 0.25 / 0.5 / 0.75。真夜中、日の出、南中、日の入り。FR-TOD-02、FR-TOD-03 と同じ値）の画像テスト（`test_time_of_day`。時刻は固定し、再生しない。Q-TOD-07）。許容値は D-TST-04 の「画像テスト」行。承認前の画像は「候補との差」で判定する（U-03-4）。
- (f) FR-PLAY-01〜03、FR-ANIM-04 の条件が、デモのシーンで通る。

エディタからの操作は FR-TIME-01〜03、FR-TOD-01、FR-PLAY-01〜03 の条件に従う。(a)〜(f) は `RunTests.bat` で判定する。目視（L3）は、最後の人の確認で、デモの通し再生を 1 回だけ行う（FR-DEMO-02 と同じ 1 回で兼ねる）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 資材 | `Assets/Scenes/demo_outdoor.scene`、`.meta` | — | [43_資材](../../仕様書/キャラクター/43_資材.md) §3.2 の暫定の規則で組む: キャラクターを原点、半径 4〜15 m に Forest Nature Pack の木、岩、草、茂み、半径 25〜50 m に City Builder Bits の建物を 6 倍、南（−Z）の空を開ける、地面は単色（草の色）の Lit の平面。Time Of Day（`time` 0.0 で保存）、Sun Source の Directional Light、Global Volume（Physically Based Sky、Exposure）、Clip Key Input を付けたキャラクター（エンティティの名前は `Character`。Animator の Clips[0] アイドル、Clips[1] 歩行。決めたこと 9）、Orbit Camera を付けたメインカメラを置く。テストシーン（`Tests/Scenes/` の `test_` で始まるもの。D-TST-09）とは分ける |
| 資材 | `Tools/Make-DemoOutdoorScene.ps1`（消す） | — | D-PH-70 で消す。デモのシーン、Global Volume の Profile（`Assets/Scenes/demo_outdoor.volumeprofile` と `.meta`）、地面のマテリアル（`demo_outdoor_ground.mat` と `.meta`）、資材の `.meta` の subAssets は、Git に入っているファイルを正本にする（決めたこと 10） |
| 資材 | `Assets/LICENSES.json`（直す） | — | デモのシーンの `source` を「自作（エディタで組んだシーン）」にする。`Check-Licenses` が通ること |
| テスト | `Tests/Editor.UiTests/DemoSceneRoundTripTests.cs` | — | UI 自動化で、エディタに `Assets/Scenes/demo_outdoor.scene` を開かせ、変えずに保存させる（作業用のコピーで行い、Git のファイルは書き換えない）。保存した `.scene` が元のファイルとバイト単位で同じことを確かめる（決めたこと 10） |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（足す） | `--day-length <秒>`、`--frame-stats <path>`（`--play` は FR-ANIM-02 で足したもの） | `--play`（FR-ANIM-02 で足したもの）: 起動したら再生の状態にする。`--day-length`: すべての `TimeOfDay::day_length` を上書きする。`--fixed-delta`（FR-ANIM-03 で足したもの）: 毎フレームの経過時間を固定する。`--frames` を省いて `--play` と `--day-length` を渡したときは、フレーム数を `round(day_length / fixed_delta) + 1` にする（時刻 0 から 1 まで。決めたこと 2）。数でない値や、`--frame-stats` だけを渡したときは終了コード 2（D-ENG-57） |
| RenderPipeline | `RenderPipeline/FrameStatistics.h/.cpp` | `SDEngine::RenderPipeline::AddFrameStatisticsPass()`、`FrameStatisticsReadback` | `--frame-stats` のときだけ登録するパス。Tonemap のあと、出力エンコードの前の線形の値（FR-RND-02 の Tonemap の出力）を読み、NaN の数、Inf の数、Rec.709 の輝度（0.2126 R + 0.7152 G + 0.0722 B）の和を、Compute のグループごとの和 → 1 つの和の 2 段で集め、読み戻しのリング（3 フレーム分）に写す。平均は CPU で和 ÷ 画素数。読み戻しは数フレーム遅れて届くので、フレーム番号と一緒に受け、最後のフレームのあとに残りを待って書く |
| シェーダ | `Runtime/Shaders/FrameStatistics.hlsl` | `CSReduceTile`、`CSReduceFinal` | 上の 2 段の集計。和は `uint` の NaN / Inf の数と、`float` の輝度の和（グループの中は共有メモリで足し、グループの結果は倍精度を使わずに 2 段目で足す） |
| Runtime.exe | `Runtime/Runtime/DemoRunStats.h/.cpp` | `SDEngine::DemoFrameRecord`、`DemoRunStats`、`JudgeDemoRun()` | フレームごとの記録（フレーム番号、時刻、NaN の数、Inf の数、平均輝度、ボーンの変化の最大の角度）を固定の大きさの配列（フレーム数で 1 回だけ確保）にためる。`JudgeDemoRun(stats, max_luminance_delta)` が (a)〜(d) の判定と、隣り合うフレームの差の最大値を返す。GPU を使わないので doctest で確かめる |
| Runtime.exe | `Runtime/Runtime/main.cpp`（足す） | — | `--frame-stats` のとき、毎フレーム、Clip Key Input を付けたエンティティ（無ければ最初の Animator）の Humanoid のボーンのローカル回転を、フレーム 0 の値と比べた最大の角度を記録する。最後に `<path>`（CSV。1 行目は列の名前）を書き、`JudgeDemoRun` の結果を標準出力に 1 行で出す。判定が FAIL なら終了コード 1 |
| テスト | `Tests/tolerances.json`（足す） | `demo_flicker_max_luminance_delta` | 0.1（40_検証 §3.7 の「通し再生の健全性」の行）。足すときは FR-TST-05 の順番（§3.7 → §3.9 に行とハッシュ → `tolerances.json`）に従う |
| テスト | `Tests/RunTests.bat`（足す） | `L2 demo run` の行 | `Runtime.exe --scene Assets/Scenes/demo_outdoor.scene --play --day-length 60 --fixed-delta 0.0333333 --frame-stats Build/demo_frame_stats.csv --debug-layer` を回し、終了コードで PASS / FAIL を出す。(c) の測った最大値と、かかった時間を結果の行に書く |
| テスト | `Tests/Runtime.Tests/Demo/DemoRunStatsTests.cpp` | — | `JudgeDemoRun` の判定（(a)〜(d) のそれぞれが FAIL になる記録） |
| テスト | `Tests/Runtime.Tests/Demo/DemoSceneTests.cpp` | — | (f) のうち CPU テストのもの（FR-PLAY-02、FR-PLAY-03、FR-ANIM-04）を、デモのシーンを読み込んで動かす。11 のテストの fixture にシーンのファイルを渡す形にする（決めたこと 3） |
| テスト | `Tests/Editor.UiTests/PlayInputTests.cs`（足す） | — | (f) のうち UI 自動化のもの（FR-PLAY-01 の 2）を、`test_play_input.scene` と `Assets/Scenes/demo_outdoor.scene` の 2 つで回す（`[Theory]`）。Current Clip はランタイムのログの 1 行で読む（D-EDT-16。FR-PLAY-01 の決めたこと 6） |

### 手順

1. デモのシーンと Volume Profile は Git に入っているものを使う（D-PH-70。2026-12-03 より前は `Make-DemoOutdoorScene.ps1` で作っていた）。`DemoSceneRoundTripTests` で、エディタで開いて保存しても中身が変わらないことを確かめる。キャラクター（約 1.6 m）と木（約 4.2 m）と建物（6 倍で約 9.9 m）の高さの比を測って記録する（43_資材 §3.2）。
2. `DemoRunStats` と `JudgeDemoRun` を作る。テストを先に書く（下の 1）。
3. `--day-length`、`--frame-stats` を足し、FR-ANIM-02 で作った `--play` に、`--frames` を省いたときのフレーム数の求め方を足す（決めたこと 8）。引数の誤りのテスト（`CommandLineTests`）を先に書く（下の 2）。
4. `FrameStatistics.hlsl` と `AddFrameStatisticsPass` を作る。既知の画像（NaN と Inf を 1 画素ずつ入れた 4 × 4 と、一様な灰色）で、数と平均が合うことを GPU のテスト（D-TST-11）で確かめる（下の 3）。
5. `tolerances.json` に `demo_flicker_max_luminance_delta` を足し（§3.7 → §3.9 → JSON の順）、`RunTests.bat` に `L2 demo run` の行を足す。
6. `DemoSceneTests` と、`PlayInputTests.cs` の `[Theory]` を足す。
7. `RunTests.bat` を Debug と Release で回す。(c) の最大値と通し再生にかかった時間を、FR-DEMO-01 の補足と [実装で確定すること](../../仕様書/実装で確定すること.md) の行に記録する。
8. `--count-allocations --play` でデモのシーンを回し、毎フレームのヒープ確保が 0 であることを確かめる（`--frame-stats` の記録の配列は起動時に 1 回だけ確保する）。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/Demo/DemoRunStatsTests.cpp
TEST_CASE("demo run passes when every frame is finite, in range, smooth and the bones move")
{
    const auto stats = MakeStats({{.mean_luminance = 0.20f}, {.mean_luminance = 0.25f, .bone_change_degrees = 3.0f}});
    const auto verdict = SDEngine::JudgeDemoRun(stats, 0.1f);
    CHECK(verdict.passed);
    CHECK(verdict.max_luminance_delta == doctest::Approx(0.05f));
}

TEST_CASE("each of the four conditions fails the demo run on its own")
{
    CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.nan_count = 1, .mean_luminance = 0.2f}}), 0.1f).passed);  // (a)
    CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.mean_luminance = 0.0f}}), 0.1f).passed);                  // (b) 0 は外
    CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.mean_luminance = 1.0f}}), 0.1f).passed);                  // (b) 1 は外
    CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.mean_luminance = 0.2f}, {.mean_luminance = 0.31f, .bone_change_degrees = 1.0f}}), 0.1f).passed);  // (c)
    CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.mean_luminance = 0.2f}, {.mean_luminance = 0.2f}}), 0.1f).passed);  // (d) ボーンが動かない
}

// 2. Tests/Runtime.Tests/Runtime/CommandLineTests.cpp（無ければ作る）
TEST_CASE("play with day length and fixed delta derives the frame count from time 0 to 1")
{
    const auto options = SDEngine::ParseCommandLine({"--scene", "a.scene", "--play", "--day-length", "60", "--fixed-delta", "0.0333333"});
    REQUIRE(options.has_value());
    CHECK(options->frames == 1801);
}

TEST_CASE("frame stats without play is an argument error")
{
    // --frame-stats だけ → 終了コード 2（D-ENG-57）。--day-length abc → 終了コード 2
}

// 3. Tests/Runtime.Tests/RenderPipeline/FrameStatisticsGpuTests.cpp（GPU のテスト。D-TST-11）
TEST_CASE("frame statistics counts NaN and Inf and averages Rec.709 luminance")
{
    // 4 × 4 の R16G16B16A16_FLOAT に NaN 1 画素、+Inf 1 画素、残りを (0.5, 0.5, 0.5) で置き、
    // NaN 1、Inf 1、平均輝度 = 0.5 × 14 / 16（NaN と Inf の画素は和に入れない）を確かめる
}
```

```csharp
// Tests/Editor.UiTests/PlayInputTests.cs（足す）
[Theory]
[InlineData("Tests/Scenes/test_play_input.scene")]
[InlineData("Assets/Scenes/demo_outdoor.scene")]
public async Task PressingTwoInGameViewSwitchesCurrentClipToOne(string scene) { /* FR-PLAY-01 のテストの本体をそのまま */ }
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) NaN と Inf が無い | `RunTests.bat` の `L2 demo run`（`--play --day-length 60 --fixed-delta 0.0333333 --frame-stats`）の記録で、全フレームの数が 0 | `Build/test-results.txt` の `L2 demo run` の行、`Build/demo_frame_stats.csv` |
| (b) 平均輝度が 0 と 1 の間 | 同じ記録で、全フレームが 0 < L < 1 | 同上 |
| (c) 隣のフレームとの差 ≤ 0.1 | 同じ記録で、隣り合うフレームの差の最大値が `demo_flicker_max_luminance_delta` 以下。最大値を結果の行に書いて記録する | 同上と、補足に写した最大値 |
| (d) ボーンの Transform が変わる | 同じ記録で、フレーム 0 と比べたボーンの回転の最大の角度が、どれかのフレームで 0.01° を超える（決めたこと 5） | 同上 |
| (e) 時刻 4 パターンの画像テスト | FR-TOD-03 の `test_time_of_day` の 4 つの画像テスト（候補との差）がそのまま通る | `Build/test-results.txt` の L2 の行 |
| (f) 再生中の操作がデモのシーンで通る | `DemoSceneTests`（L1）と、`PlayInputTests.cs` のデモのシーンの行（L2）。UI 自動化の部分は、FR-PLAY-01 で L3 に移したときは同じく L3 に移す（42_デモ §2 の注） | `Build/test-results.txt` の doctest と UI 自動化の行 |
| （補助）デモのシーンが正本であること（D-PH-70） | `DemoSceneRoundTripTests`（L2 UI 自動化）で、開いて保存した `.scene` が元と同じ。`Make-DemoOutdoorScene.ps1` が無く、`git grep Make-DemoOutdoorScene -- ':!docs'` が 0 件 | `Build/test-results.txt` の UI 自動化の行 |
| （補助）判定と集計 | `DemoRunStatsTests`、`CommandLineTests`（L1）、`FrameStatisticsGpuTests`（GPU のテスト） | `Build/test-results.txt` |
| （共通）Debug Layer、ヒープ確保 | 通し再生でエラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。`--count-allocations --play`） | `Build/test-log.txt`、`Build/test-results.txt` |
| L3（通し再生の目視） | 最後の人の確認で 1 回（[99_人の確認](../99_人の確認.md)。FR-DEMO-02 と兼ねる） | — |

### 先に要るもの

- 再生中の操作のすべて: 再生中のクリップの切り替え（FR-ANIM-04）、再生中の入力の受け取り（FR-PLAY-01）、キーでのクリップの切り替え（FR-PLAY-02）、再生中のカメラ（FR-PLAY-03）
- 再生と時間: FR-TIME-01〜03。時刻: FR-TOD-01〜05。露出: Exposure（自動・物理カメラ）（FR-PP-03）
- アニメーション: FR-ANIM-01〜03、スキニング（glTF の skin 変形）（FR-TOON-05）
- 大気散乱の空と環境光（FR-RND-05）、影（CSM・シャドウアトラス）（FR-RND-04）、TAA とジッタ（FR-RND-06）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）、許容値と golden の変更履歴（FR-TST-05）
- 資材の同梱（FR-AST-01）、資材のライセンスとクレジットの明記（FR-AST-02）

### 実装で確かめること

- 通し再生（1801 フレーム）にかかる時間。`RunTests.bat` の全体が長くなりすぎるとき（目安 3 分を超えるとき）は、Release だけで回すか、`--day-length` と `--fixed-delta` を変えるかを、測った時間を補足に書いてから決める（Q-DEMO-02 の「短くしすぎない」を守る）。
- TAA（FR-RND-06）と自動露出（FR-PP-03）の追従で、日の出と日の入りの前後に (c) の差が大きくならないか。大きいときは最大値を記録し、許容値は変えない（[development-rules](../../development-rules.md) §2.2）。
- 時刻 1.0 の次のフレームで時刻が 0 に戻るときの扱い（FR-TOD-01 の進め方）。通し再生は 1.0 で止まる（フレーム数で終わる）ので、戻る前に終わることを確かめる。
- 資材の拡大の倍率（6 倍）で、遠景が空気遠近（FR-TOD-04）で見えるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. ヘッドレスの通し再生は、Runtime.exe の `--play`、`--day-length <秒>`、`--fixed-delta <秒>`、`--frame-stats <path>` で行う（D-EDT-16 で決定記録に入った）。この要件で足すのは `--day-length` と `--frame-stats` で、`--play` は FR-ANIM-02、`--fixed-delta` は FR-ANIM-03 で作ったものを使う（決めたこと 8）。Day Length と経過時間の値は、Q-DEMO-02 に沿って着手時に決めて記録する。
2. (b)(c) の平均輝度は、最終出力（トーンマップ後、出力エンコードの前の線形の値）の Rec.709 の輝度の、画面全体の平均で測る。
3. デモのシーンは `Assets/Scenes/demo_outdoor.scene` に置く（置き場所は D-ENG-52）。テストシーン（`test_` で始まる）とは分ける。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. （D-PH-70 で置き換えた。決めたこと 10 を見る）自己解決（D-PH-31）: デモのシーンは、手で置かず、`Tools/Make-DemoOutdoorScene.ps1`（固定のシードで §3.2 の規則どおりに置き、YAML を書く）で作り、UI 自動化でエディタに 1 回開かせて保存させる（D-TST-15）。生成物の `.scene` を Git に入れる。理由: 最後の人の確認で置き方の暫定値（半径、倍率、南の開け方）が変わっても、スクリプトの値を変えて作り直すだけで済む。
5. 自己解決（D-PH-31）: 通し再生の暫定値は `--day-length 60`（S-16 の既定 120 秒の半分）、`--fixed-delta 0.0333333`（30 fps）、フレーム数は `round(day_length / fixed_delta) + 1` = 1801（時刻 0 から 1 まで）。(d) は、フレーム 0 と比べた Humanoid のボーンのローカル回転の最大の角度が 0.01° を超えるフレームがあれば「変わる」とする。どの値も、測った値と時間を記録し、最後の人の確認で決める。理由: Q-DEMO-02 の「短くしすぎない」を守りながらテストの時間を抑え、値は引数とスクリプトの 1 か所で変えられる。
6. 自己解決（D-PH-31）: (a)〜(d) の判定は Runtime.exe の中の `JudgeDemoRun()`（純粋な関数）で行い、終了コード（0 / 1）で `RunTests.bat` に返す。フレームごとの値は CSV（`Build/demo_frame_stats.csv`）に書く。(c) の許容値は `Tests/tolerances.json` の `demo_flicker_max_luminance_delta` から読む。理由: 判定を doctest で確かめられ、FR-DEMO-02 が同じ記録の形に列を足すだけで使える。
7. 自己解決（D-PH-31）: (f) の CPU テストは、11 のテストの fixture がシーンのファイルを受け取れる形にして、デモのシーンでも同じテストを回す（別のテストを書き直さない）。UI 自動化は FR-PLAY-01 のテストを `[Theory]` にして 2 つのシーンで回す。理由: 再生中の操作の条件を 1 か所で持ち、シーンを足すときは行を 1 つ足すだけで済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

8. `--play`（起動したら `PlayController::SetState(Playing)` にするだけの最小の形）は、表でいちばん前に `--count-allocations --play` を使う「Animator コンポーネントとボーン更新」（FR-ANIM-02。07）で作る。11 の再生中の操作の要件と、この要件は、それを使う。この要件では、`--frames` を省いて `--play` と `--day-length` を渡したときのフレーム数（決めたこと 5）と、`--frame-stats` だけを渡したときの引数の誤りを足す。理由: ヒープ確保の確認（NFR-11）に `--play` を使う最初の要件で作れば、後ろの要件が先の要件の引数を待たずに済み、この要件は足す分だけで済む（D-PH-17）。
9. キャラクターのエンティティの名前は `Character` にする（デモのシーンと `test_play_input.scene` の両方）。切り替えのログ（FR-ANIM-04）は「`Animator: Character clip -> <番号>`」になり、UI 自動化（FR-PLAY-01 の `PlayInputTests`）は 2 つのシーンで同じ文字列を待つ。理由: `[Theory]` の 2 つの行で待つ文字列を変えずに済み、FR-ANIM-04 と FR-PLAY-01 のテストに書いた名前に合う。

### 決めたこと（2026-12-03。利用者の指示。D-PH-70）

10. 決めたこと 4 を置き換える。デモのシーン（`demo_outdoor.scene`）、Volume Profile、地面のマテリアルと、それぞれの `.meta` は、Git に入れたファイルを正本にする。置き方を変えるときは、エディタで開いて直して保存する（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.2 の暫定の規則を最後の人の確認で変えるときも同じ）。`Tools/Make-DemoOutdoorScene.ps1` は消す。エディタで開いて保存しても中身が変わらないことを `DemoSceneRoundTripTests`（UI 自動化）で確かめる。理由: スクリプトで作り直すと、エディタで直した置き方が消える。シーンを作って保存するのはエディタの役目である。

### やり直す範囲（2026-12-03。D-PH-70）

この要件は、通し再生（(a)〜(d)）と (f) を 2026-11-29 に確かめ済み。やり直すのは次の 4 つだけで、ほかのファイルは変えない。

1. 資材の `.meta`（KayKit と City Builder Bits の `.gltf.meta` の subAssets）と、デモのシーンが参照する GUID が、スクリプト無しで Git の中でそろっていることを確かめる（エディタでシーンを開いて、Missing の参照が 0）。
2. `Tools/Make-DemoOutdoorScene.ps1` を消し、`Assets/LICENSES.json` の `source` を直す。
3. `DemoSceneRoundTripTests` を足して通す。保存で中身が変わるときは、テストを緩めず、エディタの書き出しかシーンのどちらが違うかを調べて直す（[development-rules](../../development-rules.md) §2.2）。シーンを直したときは、通し再生（`L2 demo run`）と `DemoSceneTests` を回し直す。
4. 補足の「エディタで開いて保存する手順は未検証」を、テストの結果に書き換える。
