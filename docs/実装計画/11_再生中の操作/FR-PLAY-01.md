# FR-PLAY-01 再生中の入力の受け取り

| 項目 | 内容 |
|---|---|
| まとまり | [11 再生中の操作](../11_再生中の操作.md) |
| 仕様書 | [31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) §2）、D-PLAY-01、Q-VP-07、D-ECS-06、D-ECS-09、D-EDT-16、[40_検証](../../仕様書/品質/40_検証.md) §3.6、規約から作った。

### 受け入れ条件（仕様書のまま）

1. CPU テスト: 停止中、一時停止中、フォーカスが無いときに入力を注入しても、システムが読む入力が空になる。
2. UI 自動化（FlaUI、L2。D-PH-10。[40_検証](../../仕様書/品質/40_検証.md)）の統合テストを 1 本置く: 再生中に Game View にフォーカスを置いて実際の 2 キーを送り、Clip Key Input を付けたエンティティの Current Clip が 1 になる。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Core | `Core/InputCollector.h/.cpp` | `SDEngine::InputCollector` | ランタイムの Game View のウィンドウ（エディタに埋め込んだ子ウィンドウ。Q-VP-07）の `WndProc` から、キー、右ボタン、マウスの移動量、ホイール、フォーカスの出入りを集める。W 版のウィンドウのメッセージを受ける（D-ENG-43）。入力の型と並びは、Scene View のカメラ操作（FR-SV-03）で作った `Core/Input`（`InputEvent`、`InputQueue`）を使う |
| Scene | `Scene/PlayInput.h` | `SDEngine::Scene::PlayInput` | ランタイムの 1 つのリソース（ECS の world に 1 つ）。押されたキー、マウスの移動量、右ボタン、ホイールの量、Game View のフォーカス、再生の状態を持つ。テストから値を注入できる |
| Scene | `Scene/PlayInputSystem.h/.cpp` | `SDEngine::Scene::PlayInputSystem` | Initialization の段階（D-ECS-06）で、`InputCollector` の値を `PlayInput` に移す。停止中、一時停止中、フォーカスが無いときは空にする。停止中も空にするため、動く時の区別は「常に」で登録する（D-ECS-09）。コマ送りの 1 フレームでは、そのフレームの入力を入れる（FR-TIME-01） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | Game View のウィンドウに `InputCollector` をつなぐ。入力のメッセージは通信に足さない（21_通信と同期） |
| テスト | `Tests/Runtime.Tests/Scene/PlayInputTests.cpp` | — | 受け入れ条件 1 |
| テスト | `Tests/Editor.UiTests/PlayInputTests.cs` | — | 受け入れ条件 2。本物の Editor.exe を起動し、再生、Game View へのフォーカス、2 キーの送信を FlaUI で行う。Current Clip は、クリップを替えたときにランタイムが出す情報のログの 1 行（FR-ANIM-04）を、Console（FR-EDT-12 の経路）で待って読む（D-EDT-16。通信のメッセージは足さない） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 停止中、一時停止中、フォーカス無しで空 | `PlayInputTests`: 3 つの状態それぞれで `InputCollector` に入力を注入し、`PlayInputSystem` を 1 回動かして `PlayInput` が空であることを確かめる。再生中でフォーカスありのときだけ値が入ることも確かめる | doctest の結果（`Build/test-log.txt`） |
| 2. 実際の 2 キーで Current Clip が 1 | `Tests/Editor.UiTests/PlayInputTests.cs`（L2）。2 キーを送ったあと、Console に替えた先の番号 1 のログの行が出るのを待つ。別プロセスの子ウィンドウにキーを送れないと分かったとき（Scene View を作るときに確かめる。[40_検証](../../仕様書/品質/40_検証.md) §3.6）は、この条件を L3 に移し、最後の人の確認で見る（決めたことの 2） | `Build/test-results.txt` の UI 自動化の行 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- 再生と停止（FR-TIME-02）、時間の一時停止とコマ送り（FR-TIME-01）
- Game View（FR-GV-01）
- システムの自己登録と毎フレーム実行（FR-ECS-03）
- ログとシェーダエラーの Console 表示（FR-EDT-12）
- 受け入れ条件 2 は、キーでのクリップの切り替え（FR-PLAY-02）と再生中のクリップの切り替え（FR-ANIM-04）も要る

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. UI 自動化のテストは、Current Clip を、クリップを替えたときにランタイムが出す情報のログの 1 行（FR-ANIM-04）で読む。テストは Console（FR-EDT-12 の経路）でその行を待つ。通信のメッセージは足さない（D-EDT-16 と同じ）。
2. FlaUI で別プロセスの子ウィンドウにキーを送れるかは、Scene View を作るときに確かめた結果（[40_検証](../../仕様書/品質/40_検証.md) §3.6）に従う。送れなければ、受け入れ条件 2 を L3 に移し、最後の人の確認で見る。
- 並びの問題（D-PH-16）: 「再生中のキー入力」（FR-PLAY-01）と FR-PLAY-02 は互いに依存するので、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。
