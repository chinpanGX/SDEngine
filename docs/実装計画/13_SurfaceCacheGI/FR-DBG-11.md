# FR-DBG-11 GI デバッグパネル

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§3.5、§4 の S-14）、D-GI-09、Q-DBG-05、D-DBG-06、D-TST-11、D-ENG-52、[40_検証](../../仕様書/品質/40_検証.md) §3.6、§3.7、規約から作った。

### 受け入れ条件（仕様書のまま）

表示ごとの画像テスト（D-TST-04 の画像テスト行）。

表示: GI Only、Cell Index、Sample Count、Patch Age、Hash Occupancy（グラフ）、レイの可視化。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheDebugPanel` | Rendering Debugger の GI パネル。登録の仕組み（FR-DBG-01）で自己登録する。ウィジェット: Debug View（Off / GI Only / Cell Index / Sample Count / Patch Age）、Ray visualization、選んだ画素の座標（決めたことの 2）、Hash Occupancy のグラフ、パッチ数とパスの時間（S-14） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheDebugViewPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheDebugViewPass` | Debug View の 4 つの表示を出力に描く。GI Only は、Deferred Lighting の「間接拡散の項だけを出す」モード（FR-GI-04 の決めたことの 1）を使う |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheRayVisualizationPass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheRayVisualizationPass` | パネルの「選んだ画素の座標」のパッチから出たレイを線で描く |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheStatistics.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheStatistics` | Hash Occupancy、パッチ数を GPU から読み戻す（数フレーム遅れでよい）。Realtime GI の状態パネル（FR-LGT-02）も同じ値を使う |
| シェーダ | `Runtime/Shaders/SurfaceCache/DebugView.hlsl`、`RayVisualization.hlsl` | — | 上の 2 つのパス（置き場所は D-ENG-52） |
| Editor | Rendering Debugger のグラフのウィジェット（FR-DBG-01 の組み立てで作る） | — | Hash Occupancy の時系列のグラフ。登録内容から組み立てる |
| Editor | Scene View のクリック（FR-SV-04 のピッキングの経路） | — | GI パネルを開いているとき、Scene View でクリックした画素の座標を、パネルの「選んだ画素の座標」のウィジェットに書く（`DebugSetWidget`） |
| テスト | `Tests/RunTests.bat` の L2 の行 | — | ランタイムが描く 4 つの表示とレイの可視化の画像テスト（`test_cornell_box`）。画像の比較は画像比較 CLI（`Runtime.exe --compare`。FR-TST-01）で行う（D-TST-11）。候補として `Tests/Images/` に保存し、候補と比べる |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheStatisticsTests.cpp` | — | Hash Occupancy の CPU テスト（D-DBG-06）。ランタイムが送る値が、GPU から読み戻した値と一致する |
| テスト | `Tests/Editor.Tests/Debugger/SurfaceCacheDebugPanelViewModelTests.cs` | — | Hash Occupancy のグラフの ViewModel が、受けた値を時系列に並べる（D-DBG-06） |

- SCGI オーバーライドの拡張項目の Debug View は作らない（Q-DBG-05）。表示はこのパネルにまとめる（D-GI-09）。
- ヘッドレスの画像テストで Debug View と画素の座標を選ぶ起動の引数は、D-EDT-16 の一覧に無い。[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の行に足してから使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| GI Only、Cell Index、Sample Count、Patch Age の画像テスト | Debug View を 1 つずつ選んでヘッドレスで描き、候補と比べる（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。Cell Index の色はセルから決まる値にする（乱数の種を固定） | `Build/test-results.txt` の L2 の行、候補の画像 |
| レイの可視化の画像テスト | 画素の座標をウィジェットの値として直接与えてヘッドレスで描き、候補と比べる | 同上 |
| Hash Occupancy（グラフ） | 画像テストにしない（D-DBG-06。UI の画素は比べない。[40_検証](../../仕様書/品質/40_検証.md) §3.6）。`SurfaceCacheStatisticsTests` で値を、`SurfaceCacheDebugPanelViewModelTests` でグラフの並びを確かめる | doctest と xUnit の結果 |
| パネルが登録内容から組み立てられる | 登録の仕組み（FR-DBG-01）の ViewModel テストに、GI パネルの要素がそろうことを足す | xUnit の結果 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）
- Rendering Debugger の登録の仕組み（FR-DBG-01）、パスごとの GPU 時間（FR-DBG-03）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Hash Occupancy のグラフは、ランタイムが送る値が GPU から読み戻した値と一致することを CPU テストで、グラフの ViewModel が値を並べることを ViewModel テストで確かめる。画像テストは、ランタイムが描く 4 つの表示とレイの可視化だけにする（D-DBG-06 と同じ）。
2. レイの可視化の画素は、パネルのウィジェットに「選んだ画素の座標」を持たせて選ぶ。Scene View のクリックはその値を書き、テストは座標を直接与える。
