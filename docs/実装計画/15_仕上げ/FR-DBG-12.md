# FR-DBG-12 Rendering Debugger のゲーム画面上のオーバーレイ

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2）、Q-DBG-03、D-ENG-08、D-ENG-37、D-ENG-42、[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §3.5、規約から作った。任意で、完成の定義に入らない。Rendering Debugger の登録の仕組み（FR-DBG-01）を使う。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。

### 受け入れ条件（仕様書のまま）

(a) 登録の一覧から作った ImGui の要素の数と名前が、エディタの Rendering Debugger の ViewModel と一致する（CPU テスト）。(b) オーバーレイで値を変えると、エディタで変えたときと同じ登録の値が変わる（統合テスト。入力は `InjectInput` で送る）。(c) オーバーレイを出していないときは画面が変わらない（既存の画像テストの golden が通る）

要件: Rendering Debugger のパネルを、ゲーム画面の上のオーバーレイとしても出す。Dear ImGui で、エディタの Rendering Debugger と同じ登録内容（FR-DBG-01）を描く。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/DebugOverlay.h/.cpp` | `SDEngine::RenderPipeline::DebugOverlay` | FR-DBG-01 の登録の一覧（パネル、タブ、ウィジェット）を読み、Dear ImGui のウィジェットに置き換えて描く。ウィジェットの変更は、エディタからの変更（`DebugSetWidget`）と同じ処理に渡す |
| RenderPipeline | ImGui のパス（パス 17。D-RND-01）（変える） | — | オーバーレイが有効なとき、Game View のビューポートの ImGui に重ねて描く（D-ENG-08）。Scene View には出さない（決めたことの 1） |
| Editor | Rendering Debugger のウィンドウ（FR-DBG-01 で作ったもの。変える） | メニューの「ゲーム画面に重ねる」 | オーバーレイの ON / OFF |
| テスト | 登録一覧の CPU テスト | — | ImGui と ViewModel の要素数と名前を照合する |
| テスト | オーバーレイの入力統合テスト | `InjectInput` | エディタからの編集と同じ登録の値が変わることを確かめる |
| テスト | 既存の画像テスト | — | 非表示時に既存の golden が通ることを確かめる |

- 毎フレームの処理なので、定常状態でヒープを確保しない。Release でオーバーレイを有効にし、NFR-11 のテストで確かめる。ラベルは準備のときに作った文字列を渡すか、`"%.*s"` で渡す（D-ENG-37、D-ENG-42、NFR-11）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) 登録した要素の数と名前 | CPU テストで登録一覧から作った ImGui 要素の数と名前をエディタの Rendering Debugger の ViewModel と照合する | `Build/test-log.txt` |
| (b) 値の変更 | Ctrl+Backspace で表示し、統合テストで `InjectInput` を使って値を変更する。エディタで変更したときと同じ登録の値が変わることを確かめる | `Build/test-log.txt` |
| (c) 非表示時の画像 | オーバーレイを出さず、既存の画像テストが元の golden で通ることを確かめる | `Build/test-log.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- ビューポートの ImGui（23_SceneView の「ビューポート内オーバーレイ表示」）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 決めたこと（2026-11-22）

1. オーバーレイは Game View だけに出し、Rendering Debugger のウィンドウのメニューから ON / OFF する（D-PH-15）。
2. オーバーレイを作る（D-PH-22）。Ctrl+Backspace で出し入れし、登録内容・入力・非表示時の画像を検証する（D-DBG-07）。
