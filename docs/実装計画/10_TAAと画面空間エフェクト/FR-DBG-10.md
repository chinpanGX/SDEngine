# FR-DBG-10 露出ヒストグラムと TAA 確認表示

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」の表、D-DBG-02、D-DBG-03、Q-DBG-01）から作った。TAA の確認表示は「TAA と画面空間エフェクト」のとき（まとまりのファイルの補足）。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 表示ごとの画像テスト（D-TST-04 の画像テスト行）。

要件: 露出のヒストグラム（Exposure（自動・物理カメラ）のあと）、モーションベクトル、TAA の確認用の表示（TAA とジッタのあと）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/PostTaaDebugPanel.cpp` | `PostTaaDebugPanel` | Rendering Debugger の「Post / TAA」パネル。C++ のマクロで自己登録し（D-DBG-02、D-EDT-09）、表示を選ぶ enum のウィジェットを持つ（Q-DBG-01）。WPF は登録内容から画面を組み立てるので、エディタ側の新しいファイルは無い |
| RenderPipeline | `RenderPipeline/Debug/ExposureHistogramDebugPass.h/.cpp` | `AddExposureHistogramDebugPass` | 露出のヒストグラム（FR-PP-03 のヒストグラムのバッファ）と、今の EV、Histogram Percentages の範囲を描く（描き方は確認したいこと 1） |
| RenderPipeline | `RenderPipeline/Debug/MotionVectorDebugPass.h/.cpp` | `AddMotionVectorDebugPass` | Motion Vectors（`R16G16_FLOAT`。D-RND-02）を色にして全画面に出す |
| RenderPipeline | `RenderPipeline/Debug/TaaDebugPass.h/.cpp` | `AddTaaDebugPass` | TAA の確認用の表示（中身は確認したいこと 2）。TAA とジッタ（FR-RND-06）のあとに作る |
| シェーダ | `Debug/ExposureHistogram.hlsl`、`Debug/MotionVectors.hlsl`、`Debug/Taa.hlsl` | — | 各表示 |
| テストシーン | `test_pp_exposure`（FR-PP-03）ほか | — | 表示ごとの画像テスト。モーションベクトルは、既知のオフセットでカメラを動かすシーン（FR-RND-06 の再投影のテストと同じもの） |

- パネルの登録のマクロと置き場所は「Rendering Debugger の登録の仕組み」（FR-DBG-01）に合わせる。
- 表示を選んでいないときは、デバッグのパスを RenderGraph に足さない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 表示ごとの画像テスト（ヒストグラム） | ヘッドレス実行（FR-TST-01）で、ヒストグラムの表示を選んで描き、画像比較の CLI で候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 1. 表示ごとの画像テスト（モーションベクトル、TAA） | 同じ形で、TAA とジッタ（FR-RND-06）のあとに判定する。それまでは、この要件を「実装済み・未検証」（理由: TAA が未作成）にする | 同上 |
| （関連）パネルの組み立て | 「Post / TAA」パネルが Rendering Debugger のパネルの一覧に現れる（FR-DBG-01 の ViewModel テストの形） | `Build/test-log.txt` の xUnit の結果 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- Exposure（自動・物理カメラ）（FR-PP-03。露出のヒストグラム）
- TAA とジッタ（FR-RND-06。モーションベクトルと TAA の表示。[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §4 の表）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **ヒストグラムを、どこに描くか。** 受け入れ条件は画像テストなので、WPF のパネルのグラフでは判定できない。おすすめ: HDRP の Exposure のデバッグ表示と同じく、ランタイムが画面に重ねて描く。WPF のパネルは表示を選ぶだけにする。
2. **TAA の確認用の表示の中身。** 仕様書は「TAA の確認用の表示」とだけ書く。おすすめ: 近傍クリップで履歴を変えた量のヒートマップと、ジッタを止めた表示の 2 つ。
3. **モーションベクトルの表示を作る時期。** まとまりのファイルの補足は「TAA の確認表示は TAA と画面空間エフェクトのとき」とだけ書くが、[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §4 の表は、モーションベクトルの表示も TAA とジッタ（FR-RND-06）のあととする。おすすめ: 仕様書の表に従い、モーションベクトルの表示も FR-RND-06 のあとに作る。
