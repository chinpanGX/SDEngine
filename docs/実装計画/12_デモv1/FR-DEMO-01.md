# FR-DEMO-01 デモ v1（屋外の時刻進行）

| 項目 | 内容 |
|---|---|
| まとまり | [12 デモv1](../12_デモv1.md) |
| 仕様書 | [42_デモ](../../仕様書/キャラクター/42_デモ.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[42_デモ](../../仕様書/キャラクター/42_デモ.md) §2）、[43_資材](../../仕様書/キャラクター/43_資材.md) §3.2、[40_検証](../../仕様書/品質/40_検証.md)、D-SCOPE-09、Q-TOD-07、U-03、D-EDT-16、D-ENG-52、D-TST-09、D-ENG-59、規約から作った。

### 受け入れ条件（仕様書のまま）

- (a) 通し再生（時刻 0 から 1。Day Length を短くした固定の経過時間で、ヘッドレス）の全フレームに NaN と Inf が無い。
- (b) 全フレームの平均輝度が 0 より大きく 1 より小さい。
- (c) 隣り合うフレームの平均輝度の差が ≤ 0.1（ちらつきの検出。暫定値（案）で進め、測った最大値を記録し、最後の人の確認で決める。[実装で確定すること](../../仕様書/実装で確定すること.md)）。
- (d) キャラクターのボーンの Transform が時間とともに変わる。
- (e) 時刻 4 パターン（0.0 / 0.25 / 0.5 / 0.75。真夜中、日の出、南中、日の入り。FR-TOD-02、FR-TOD-03 と同じ値）の画像テスト（`test_time_of_day`。時刻は固定し、再生しない。Q-TOD-07）。許容値は D-TST-04 の「画像テスト」行。承認前の画像は「候補との差」で判定する（U-03-4）。
- (f) FR-PLAY-01〜03、FR-ANIM-04 の条件が、デモのシーンで通る。

エディタからの操作は FR-TIME-01〜03、FR-TOD-01、FR-PLAY-01〜03 の条件に従う。(a)〜(f) は `RunTests.bat` で判定する。目視（L3）は、最後の人の確認で、デモの通し再生を 1 回だけ行う（FR-DEMO-02 と同じ 1 回で兼ねる）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| 資材 | `Assets/Scenes/demo_outdoor.scene`（シーンのファイル。Unity と同じ YAML。D-ENG-59。FR-ECS-06。D-ENG-52） | — | [43_資材](../../仕様書/キャラクター/43_資材.md) §3.2 の暫定の規則で組む: キャラクターを原点、半径 4〜15 m に Forest Nature Pack、半径 25〜50 m に City Builder Bits を 6 倍、南の空を開ける、地面は単色の Lit の平面。Time Of Day、Sun Source の Directional Light、Global Volume（Exposure）、Clip Key Input を付けたキャラクター（Clips[0] アイドル、Clips[1] 歩行）、Orbit Camera を付けたメインカメラを置く。エディタで作る。テストシーン（`Tests/Scenes/` の `test_` で始まるもの。D-TST-09）とは分ける |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | ヘッドレスの通し再生の引数 `--play`、`--day-length <秒>`、`--fixed-delta <秒>`、`--frame-stats <path>` を足す（D-EDT-16）。フレームごとの統計（NaN と Inf の数、平均輝度、選んだボーンの Transform）を書き出す。Day Length と経過時間の値は、Q-DEMO-02 の「1 日の長さを短くしすぎない」に沿って着手時に決めて記録する |
| RenderPipeline | `RenderPipeline/FrameStatistics.h/.cpp` | `SDEngine::RenderPipeline::FrameStatistics` | 最終出力（トーンマップ後、出力エンコードの前の線形の値）から、NaN と Inf の数と、Rec.709 の輝度の画面全体の平均を求める（GPU で集計して読み戻す） |
| テスト | `Tests/RunTests.bat`（変える） | — | 通し再生を実行し、(a)〜(d) をまとめて判定する行を足す。(c) は測った最大値を結果に書く |
| テスト | `Tests/Runtime.Tests/Demo/DemoSceneTests.cpp` | — | (f) のうち CPU テストのもの（FR-PLAY-02、03、FR-ANIM-04）を、デモのシーンを読み込んで動かす |
| テスト | `Tests/Editor.UiTests/DemoPlayInputTests.cs` | — | (f) のうち UI 自動化のもの（FR-PLAY-01 の 2）を、デモのシーンで動かす。Current Clip はランタイムのログの 1 行で読む（D-EDT-16） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) NaN と Inf が無い | `Runtime.exe --scene Assets/Scenes/demo_outdoor.scene --play --day-length <秒> --fixed-delta <秒> --frame-stats <path>` の統計で、全フレームの数が 0 | `Build/test-results.txt` の通し再生の行、統計のファイル |
| (b) 平均輝度が 0 と 1 の間 | 同じ統計で、全フレームが 0 < L < 1 | 同上 |
| (c) 隣のフレームとの差 ≤ 0.1 | 同じ統計で、隣り合うフレームの差の最大値が 0.1 以下。最大値を記録する | 同上と、記録した最大値 |
| (d) ボーンの Transform が変わる | 同じ統計で、選んだボーン（Hips など）の Transform が、最初と途中のフレームで違う | 同上 |
| (e) 時刻 4 パターンの画像テスト | FR-TOD-03 の `test_time_of_day` の画像テスト（候補との差）がそのまま通る | `Build/test-results.txt` の L2 の行 |
| (f) 再生中の操作がデモのシーンで通る | `DemoSceneTests` と `DemoPlayInputTests`。UI 自動化の部分は、FR-PLAY-01 で L3 に移したときは同じく L3 に移す | doctest と UI 自動化の結果 |
| L3（通し再生の目視） | 最後の人の確認で 1 回（[99_人の確認](../99_人の確認.md)） | — |

### 先に要るもの

- 再生中の操作のすべて: 再生中のクリップの切り替え（FR-ANIM-04）、再生中の入力の受け取り（FR-PLAY-01）、キーでのクリップの切り替え（FR-PLAY-02）、再生中のカメラ（FR-PLAY-03）
- 再生と時間: FR-TIME-01〜03。時刻: FR-TOD-01〜05。露出: Exposure（自動・物理カメラ）（FR-PP-03）
- アニメーション: FR-ANIM-01〜03、スキニング（glTF の skin 変形）（FR-TOON-05）
- 大気散乱の空と環境光（FR-RND-05）、影（CSM・シャドウアトラス）（FR-RND-04）、TAA とジッタ（FR-RND-06）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）
- 資材の同梱（FR-AST-01）、資材のライセンスとクレジットの明記（FR-AST-02）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. ヘッドレスの通し再生は、Runtime.exe に `--play`、`--day-length <秒>`、`--fixed-delta <秒>`、`--frame-stats <path>` を足して行う（D-EDT-16 で決定記録に入った）。Day Length と経過時間の値は、Q-DEMO-02 に沿って着手時に決めて記録する。
2. (b)(c) の平均輝度は、最終出力（トーンマップ後、出力エンコードの前の線形の値）の Rec.709 の輝度の、画面全体の平均で測る。
3. デモのシーンは `Assets/Scenes/demo_outdoor.scene` に置く（置き場所は D-ENG-52）。テストシーン（`test_` で始まる）とは分ける。
