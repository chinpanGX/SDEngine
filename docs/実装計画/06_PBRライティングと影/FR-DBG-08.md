# FR-DBG-08 PIX キャプチャボタン

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §1 の「PIX の位置づけ」、§2、§4 の S-07 の上の行）、U-03-3（PIX は任意）、[libraries](../../rules/libraries.md)（WinPixEventRuntime）から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

PIX がある環境でキャプチャファイルが作れる。PIX が無い環境ではスキップ（U-03-3）。PIX の GPU キャプチャ用の DLL（`WinPixGpuCapturer.dll`）が PIX のインストール先に見つかるときだけ実行し、ボタンのコマンドで次のフレームをキャプチャして、10 秒以内に、サイズが 0 より大きい `.wpix` ができる。PIX が無い環境では SKIP と結果に書き、PASS に数えない。「キャプチャを要求」の状態を作るところは、PIX が無くても ViewModel テストで確かめる。PIX は着手前に用意する（U-15）ので、「検証済み」は PIX がある環境での実行を根拠にする

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RHI | `RHI/PixCapture.h/.cpp` | `SDEngine::RHI::PixCapture` | PIX のインストール先から `WinPixGpuCapturer.dll` を探し、D3D12 のデバイスを作る前に読み込む。見つからなければ「使えない」を返す。次のフレームのキャプチャを要求し、`.wpix` に書く |
| Runtime.exe | エディタとの通信の受け口（足す） | — | キャプチャの要求のコマンドを受け、次のフレームの始めで `PixCapture` に渡す。PIX が使えるかをエディタに返す |
| Runtime.exe | `Runtime/Runtime/main.cpp`（足す） | — | ヘッドレス実行でキャプチャを要求する引数（テスト用） |
| Editor.Core | `Editor.Core/RenderingDebugger/RenderingDebuggerToolbarViewModel.cs`（足す） | `RenderingDebuggerToolbarViewModel` | Capture (PIX) のボタンのコマンド。押すと「キャプチャを要求」の状態にし、ランタイムへコマンドを送る。PIX が使えないときは無効 |
| Editor | `Editor/RenderingDebugger/RenderingDebuggerView.xaml`（足す） | — | 上の行の Capture (PIX) ボタン（S-07） |
| テスト | `Tests/Editor.Tests/RenderingDebugger/PixCaptureCommandTests.cs` | — | ボタンのコマンドで「キャプチャを要求」の状態になり、メッセージが 1 件出ることを確かめる（L1。PIX が無くても動く） |
| テスト | `Tests/Runtime.Tests/RHI/PixCaptureTests.cpp` | — | DLL が見つかるときだけ、次のフレームをキャプチャして 10 秒以内に `.wpix`（サイズ > 0）ができることを確かめる。見つからなければ SKIP |

- PIX のマーカー（FR-RG-05）とは別。マーカーは WinPixEventRuntime で常に出す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| PIX がある環境で 10 秒以内に `.wpix`（サイズ > 0）ができる | `PixCaptureTests.cpp` を `RunTests.bat` から実行する。DLL が見つかるときだけ実行し、ファイルの有無、サイズ、かかった時間を記録する | `Build/test-results.txt` の該当行（PASS か SKIP と理由）と、`.wpix` の場所とサイズ |
| PIX が無い環境では SKIP と書き、PASS に数えない | DLL が見つからない環境で同じテストを実行し、SKIP と理由が結果に出ることを確かめる | `Build/test-results.txt` の該当行 |
| 「キャプチャを要求」の状態は ViewModel テストで確かめる | `PixCaptureCommandTests.cs`（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）、パスごとの PIX マーカーとタイムスタンプ（FR-RG-05）
- PIX の導入（利用者が着手前に用意する。U-15）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`WinPixGpuCapturer.dll` をいつ読み込むか。** DLL はデバイスを作る前に読み込む必要があるが、読み込むとふだんの実行にも影響しうる。おすすめ: ランタイムの起動の引数（例 `--pix`）を付けたときだけ読み込み、エディタはその引数でランタイムを起動する設定を持つ。引数が無ければボタンを無効にする。
2. **`.wpix` の保存先。** おすすめ: `Build/Captures/` に、日時を名前にして書く（`Build/` は Git に入らない）。
