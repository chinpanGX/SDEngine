# FR-DBG-10 露出ヒストグラムと TAA 確認表示

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」の表、D-DBG-02、D-DBG-03、D-DBG-06、Q-DBG-01）から作った。モーションベクトルと TAA の表示があるので、D-PH-14 で TAA とジッタ（FR-RND-06）のあとに移した。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 表示ごとの画像テスト（D-TST-04 の画像テスト行）。

要件: 露出のヒストグラム（Exposure（自動・物理カメラ）のあと）、モーションベクトル、TAA の確認用の表示（TAA とジッタのあと）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/PostTaaDebugPanel.cpp` | `PostTaaDebugPanel` | Rendering Debugger の「Post / TAA」パネル。C++ のマクロで自己登録し（D-DBG-02、D-EDT-09）、表示を選ぶ enum のウィジェットを持つ（Q-DBG-01）。WPF は登録内容から画面を組み立て、表示を選ぶだけにするので、エディタ側の新しいファイルは無い |
| RenderPipeline | `RenderPipeline/Debug/ExposureHistogramDebugPass.h/.cpp` | `AddExposureHistogramDebugPass` | 露出のヒストグラム（FR-PP-03 のヒストグラムのバッファ）と、今の EV、Histogram Percentages の範囲を、ランタイムが画面に重ねて描く（D-DBG-06。HDRP の Exposure のデバッグ表示と同じ） |
| RenderPipeline | `RenderPipeline/Debug/MotionVectorDebugPass.h/.cpp` | `AddMotionVectorDebugPass` | Motion Vectors（`R16G16_FLOAT`。D-RND-02）を色にして全画面に出す |
| RenderPipeline | `RenderPipeline/Debug/TaaDebugPass.h/.cpp` | `AddTaaDebugPass` | TAA の確認用の表示を 2 つ: 近傍クリップで履歴を変えた量のヒートマップと、ジッタを止めた表示 |
| RenderPipeline（変更） | `TemporalAntiAliasingPass`（FR-RND-06） | — | 近傍クリップで履歴を変えた量を、デバッグ表示を選んだときだけ書き出す。ジッタを止める切り替えを持つ |
| シェーダ | `Runtime/Shaders/Debug/`: `ExposureHistogram.hlsl`、`MotionVectors.hlsl`、`Taa.hlsl` | — | 各表示 |
| テストシーン | `test_pp_exposure`（FR-PP-03）、`test_taa`（FR-RND-06） | — | 表示ごとの画像テスト。モーションベクトルと TAA の表示は、既知のオフセットでカメラを動かす `test_taa`（FR-RND-06 の再投影のテストと同じもの） |

- パネルの登録のマクロと置き場所は「Rendering Debugger の登録の仕組み」（FR-DBG-01）に合わせる。
- 表示を選んでいないときは、デバッグのパスを RenderGraph に足さない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 表示ごとの画像テスト（ヒストグラム、モーションベクトル、TAA の 2 つ） | ヘッドレス実行（FR-TST-01）で、表示ごとに選んで描き、`--compare <候補>` で候補と比べる。ヒストグラムはランタイムが重ねて描いた画面で比べる（D-DBG-06） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （関連）パネルの組み立て | 「Post / TAA」パネルが Rendering Debugger のパネルの一覧に現れる（FR-DBG-01 の ViewModel テストの形） | `Build/test-log.txt` の xUnit の結果 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- Exposure（自動・物理カメラ）（FR-PP-03。露出のヒストグラム）
- TAA とジッタ（FR-RND-06。モーションベクトルと TAA の表示。[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §4 の表）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 露出のヒストグラムは、ランタイムが画面に重ねて描く。WPF のパネルは表示を選ぶだけにする（D-DBG-06）。
- TAA の確認用の表示は、近傍クリップで履歴を変えた量のヒートマップと、ジッタを止めた表示の 2 つ。
- モーションベクトルの表示も TAA とジッタ（FR-RND-06）のあとに作る（29 §4 の表のとおり）。D-PH-14 でこの要件ごと FR-RND-06 のあとに移したので、すべての表示をこの要件の中で判定する。
