# 29 Rendering Debugger

| 項目 | 内容 |
|---|---|
| 対象 | Rendering Debugger（パネルの登録の仕組み、各パネル、PIX キャプチャボタン）（FR-DBG-01〜11、D-DBG-01〜05） |
| 状態 | 一部未確定（[未確定事項](../../未確定事項/エディタ/29_RenderingDebugger.md)） |
| 版 | v0.1（2026-11-20: マイルストーンの表記をなくした） |
| 作成日 | 2026-11-20 |
| 出典 | 草案 01 §16（FR-DBG）、02 S-07、S-08、S-14、03 §13（D-DBG）、04 と 06 §3.2、§3.3（Q-DBG）、未確認事項 U-01、U-03、U-11。優先順位は 03 > 06 > 01 > 02 > 00 |

## 1. 目的と範囲

Rendering Debugger は、描画を作りながら確かめるための道具で、優先して作る（「エディタの土台」から。D-DBG-01）。パネル（タブ）とウィジェットを C++ から登録し、WPF が登録内容から画面を自動で組み立てる（D-DBG-02）。新しいデバッグ表示は、新しいファイルを書くだけで足せる。

### 作る

- 登録の仕組み（FR-DBG-01）。
- Display Stats、パスごとの GPU 時間、Render Graph Viewer、GPU メモリ（エディタの土台と一緒に作る）。
- Volume パネル（Volume の Inspector と一緒に作る）。
- Material / Lighting のデバッグ表示、PIX キャプチャボタン（PBR ライティングと一緒に作る）。
- トゥーン用パネル（セルルックと一緒に作る）。
- 露出のヒストグラム（Exposure と一緒に作る）、モーションベクトル、TAA の確認用の表示（TAA と一緒に作る）。
- GI パネル（Surface Cache GI と一緒に作る）。

作る順番は、下の 3.1 の表（D-DBG-03）に従う。

### 作らない

- ビューポート内のオーバーレイとしての表示は、後回し（Q-DBG-03。「仕上げ」のとき。登録の仕組みは共通にしておく）。要件の扱いは [N-29-06](../../未確定事項/エディタ/29_RenderingDebugger.md)。
- SCGI オーバーライドの拡張項目としての Debug View（Rendering Debugger に一本化。Q-DBG-05）。

### PIX の位置づけ

PIX は任意（U-03-3）。Rendering Debugger（FR-DBG-01〜11）は必須のまま。FR-DBG-08 は、PIX がある環境でキャプチャファイルが作れることを条件にし、無ければスキップする。PIX は、利用者が不具合の調査で手動で使う。

### 作る順番

作る順は、「PBR ライティングと影」→「セルルック、スキニング、アニメーション」→「空、時刻、SH9」（U-01）。Material / Lighting のデバッグ表示（FR-DBG-07）と PIX キャプチャボタン（FR-DBG-08）を、「空、時刻、SH9」より前に作るか後に作るかは決めていない（[01 の未確定事項](../../未確定事項/基盤/01_概要と範囲.md) P-01-01）。

## 2. 要件

優先度は、D-SCOPE-14 により、すべて必須。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Rendering Debugger の登録の仕組み | 仕組み: パネル（タブ）とウィジェットを C++ から登録し、WPF が登録内容から画面を組み立てる。ウィジェットの変更はコマンドでエンジンに返す | 必須 | 登録内容から作られる ViewModel のテスト。「新しいパネルを足すときに既存ファイルの変更が 0」の判定方法は未確定（[N-29-02](../../未確定事項/エディタ/29_RenderingDebugger.md)） | 01 §16、D-DBG-02、D-EDT-09、S-07 | FR-DBG-01 |
| Display Stats | Display Stats: FPS、CPU / GPU のフレーム時間とその履歴 | 必須 | 値の取得の単体テスト。表示の判定は未確定（[N-29-03](../../未確定事項/エディタ/29_RenderingDebugger.md)）。01 の条件は「表示は L3」 | 01 §16、Q-DBG-02、S-07 | FR-DBG-02 |
| パスごとの GPU 時間 | パスごとの GPU 時間（タイムスタンプ、60 フレームの平均） | 必須 | 全パスの時間が出て、合計がフレームの GPU 時間の ±10% 以内（U-03-2）。測定の条件（シーン、解像度、捨てるフレーム数）は未確定（[N-29-04](../../未確定事項/エディタ/29_RenderingDebugger.md)） | 01 §16、D-RG-04、U-03 | FR-DBG-03 |
| Render Graph Viewer | Render Graph Viewer: リソースとパスの表、読み書きの種類（R / W / RW）、生存区間、カリングされたパスの表示切替、パスの絞り込み、選んだパスの詳細（種類、読み書き、キュー）。Live / Paused を切り替えられる | 必須 | FR-RG-06 の出力（[11_RenderGraph](../描画/11_RenderGraph.md)）と表示が一致する。表示の一致の判定方法は未確定（[N-29-03](../../未確定事項/エディタ/29_RenderingDebugger.md)） | 01 §16、D-DBG-04、Q-DBG-02、S-07 | FR-DBG-04 |
| GPU メモリ表示 | GPU メモリ: D3D12MA の使用量と予算、エイリアスで減った量 | 必須 | 値が D3D12MA の統計と一致する | 01 §16、S-07 | FR-DBG-05 |
| Volume デバッグパネル | Volume パネル: カメラを選ぶと、影響している Volume（Mode、Priority、Weight、影響度）と、コンポーネントのパラメータごとに各 Volume の値と最終値を出す | 必須 | 表示の値が VolumeManager の CPU テストの期待値と一致する | 01 §16、D-DBG-05、S-08 | FR-DBG-06 |
| Material / Lighting のデバッグ表示 | Material / Lighting のデバッグ表示（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割など） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行）。Scene View の Debug の設定と共有する（Q-DBG-04） | 01 §16、Q-DBG-04、S-07 | FR-DBG-07 |
| PIX キャプチャボタン | PIX キャプチャボタン（次のフレームをキャプチャする） | 必須（ボタン）。PIX の実行は任意 | PIX がある環境でキャプチャファイルが作れる。PIX が無い環境ではスキップ（U-03-3）。細目（PIX の検出、待ち時間）は [N-29-05](../../未確定事項/エディタ/29_RenderingDebugger.md)。01 の本文はまだ「PIX が必須」の書き方（[K-29-01](../../未確定事項/エディタ/29_RenderingDebugger.md)） | 01 §16、U-03 | FR-DBG-08 |
| トゥーン用デバッグパネル | トゥーン用パネル（シェーディングの段階、アウトラインだけの表示など） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行） | 01 §16、S-07 | FR-DBG-09 |
| 露出ヒストグラムと TAA 確認表示 | 露出のヒストグラム（Exposure と一緒に作る）、モーションベクトル、TAA の確認用の表示（TAA と一緒に作る） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行） | 01 §16、S-07 | FR-DBG-10 |
| GI デバッグパネル | GI パネル: GI Only、Cell Index、Sample Count、Patch Age、Hash Occupancy（グラフ）、レイの可視化 | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行） | 01 §16、D-GI-09、Q-DBG-05、S-14 | FR-DBG-11 |

注:

- 画像テストの正解は、機能のまとまりが 1 つ動いたときに利用者が承認する。承認までは「候補との差」で判定する（U-03-4）。
- 画像テストの許容値は D-TST-04（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255。決定的なパス、同じマシン）。
- FR-DBG-03 の ±10% は、未確認事項 U-03 の決定。01 の本文は「おおむね一致する」のままで、まだ反映されていない。

## 3. 決定事項

### 3.1 03 の決定（D-DBG）

| ID | 決定 | 理由・根拠 | 日付 | 出典 |
|---|---|---|---|---|
| D-DBG-01 | Rendering Debugger は優先して作る（「エディタの土台」から） | 描画を作りながら確かめるための道具 | 11-19 | 03 §13 |
| D-DBG-02 | Unity と同じく、パネル（タブ）とウィジェットをコードから登録する作りにする。C++ 側で登録し、WPF が登録内容から画面を自動で組み立てる。新しいデバッグ表示は新しいファイルを書くだけで足せる | D-ENV-09 を守れる | 11-19 | 03 §13 |
| D-DBG-03 | 作る順番は下の表の通り | 依存する機能ができた時点で足す | 11-19 | 03 §13 |
| D-DBG-04 | Render Graph Viewer は、Unity の Render Graph Viewer と同じく、リソースとパスを並べて読み書きの種類と生存区間を示し、カリングされたパスも表示できる | | 11-19 | 03 §13 |
| D-DBG-05 | Volume パネルは、各 Volume の重みとブレンド後の値を示す（Unity の Rendering Debugger にも Volume 用のパネルがある） | 最初のゴール（Volume のブレンド）の検証に使える | 11-19 | 03 §13 |

作る順番（D-DBG-03）:

| 一緒に作る機能 | 内容 |
|---|---|
| RenderGraph v1 とエディタの土台の直後 | 登録の仕組み、フレーム時間、パスごとの GPU 時間、Render Graph Viewer、GPU メモリ |
| Volume の Inspector と同時 | Volume パネル |
| PBR ライティング | Material / Lighting のデバッグ表示、PIX キャプチャボタン |
| セルルック | トゥーン用パネル |
| Exposure、TAA | 露出のヒストグラム、モーションベクトル、TAA |
| Surface Cache GI | GI パネル（D-GI-09） |

「Material / Lighting のデバッグ表示、PIX キャプチャボタン」の行を、「空、時刻、SH9」より前に作るか後に作るかは決めていない（[01 の未確定事項](../../未確定事項/基盤/01_概要と範囲.md) P-01-01）。

### 3.2 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-RG-04 | 全パスに PIX マーカーとタイムスタンプを入れる。理由: Rendering Debugger でパスごとの GPU 時間を出す | 11-18 | 03 §7 |
| D-EDT-09 | パネル、CustomEditor、PropertyDrawer は C# の属性で自己登録する。エンジン側の VolumeComponent、RenderFeature、デバッグパネルは C++ のマクロで自己登録する。理由: 既存ファイルを触らずに機能を足せる（D-ENV-09） | 11-19 | 03 §12 |
| D-ENV-09 | 機能はマクロ（C++）や属性（C#）による自己登録で足し、既存ファイルを触らない。理由: D-ENV-07 を守るため | 11-18（属性は 11-19） | 03 §3 |
| D-ENG-05（該当部分） | ライブラリ: WinPixEventRuntime（任意で Tracy） | 11-18 | 03 §4 |
| D-ENG-08 | Dear ImGui 1.93（docking ブランチ）と ImGuizmo は、エンジン側でビューポートの中だけに使う（ギズモ、Stats、アイコンなど） | 11-19 | 03 §4 |
| D-GI-09 | GI のデバッグ表示は Rendering Debugger の GI パネルにまとめる。Lighting ウィンドウには状態と統計だけを置く | 11-19 | 03 §10 |
| D-PH-02 | 最初のゴール: Hierarchy・Inspector・Scene View が動き、Global Volume のオーバーライドを追加・編集・保存できる。Rendering Debugger で、パスごとの GPU 時間・Render Graph・Volume のブレンド結果を確認できる | 11-18（11-19 更新） | 03 §14 |
| D-TST-04（画像テスト行） | 画像テスト（決定的なパス、同じマシン）: 平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 | 11-18 | 03 §15 |
| D-SCOPE-14 | 完成の定義は、01 の §2〜§18、§21、§22 の全範囲。（U-09 により、NFR を含め、任意・ストレッチ項目を除く） | 11-20 | 03 §2、U-09 |

### 3.3 04 の決定（06 §3.2、§3.3）

| ID | 決定 | 出典 |
|---|---|---|
| Q-DBG-01 | ウィジェットの種類: enum、bool、int、float、ボタン、読み取り専用の値、表、折れ線グラフ、Render Graph 用の行列表示 | 04、06 §3.2 |
| Q-DBG-02 | 値を更新する間隔: 統計は 4〜10 Hz。Render Graph はグラフの構成が変わったときと Paused にしたときに取る | 04、06 §3.2 |
| Q-DBG-03 | ビューポート内のオーバーレイとしても出すか: 後回し（「仕上げ」のとき）。登録の仕組みは共通にしておく（Unity の Rendering Debugger もビルド後にオーバーレイで使える） | 04、06 §3.3 |
| Q-DBG-04 | Scene View の Debug（描画モード切替とデバッグ表示。FR-SV-08）と Material / Lighting パネルの関係: 設定を共有する（片方で変えるともう片方に反映） | 04、06 §3.3 |
| Q-DBG-05 | SCGI オーバーライドの拡張項目 Debug View は、Rendering Debugger に一本化する（D-GI-09 に合わせ、計画書 v0.1 §8.5 の Debug View は持たない） | 04、06 §3.3 |
| Q-DBG-06 | Rendering Debugger の既定の置き場所: 下段のタブ（S-01）。Window メニューから別ウィンドウでも開ける | 04、06 §3.2 |

### 3.4 利用者の確認（未確認事項）

| ID | 決定 | 出典 |
|---|---|---|
| U-03（2） | FR-DBG-03 は、全パスの時間が出て、合計がフレームの GPU 時間の ±10% 以内。基準機は RTX 3060 Ti（確認済み）。実測で守れないときは、閾値を直すか最適化する（直すときは 03 の変更履歴に残す） | 未確認事項 U-03 |
| U-03（3） | PIX は任意に揃える。Rendering Debugger（FR-DBG-01〜11）は必須のまま。FR-DBG-08 は「PIX がある環境でキャプチャファイルが作れる。無ければスキップ」に、「PIX で見る」条件（FR-RG-05、07、08、FR-GI-07）は自前の計測での判定に替える。PIX は利用者が不具合の調査で手動で使う | 未確認事項 U-03 |
| U-03（4、5） | golden は、機能のまとまりが 1 つ動いたときにまとめて承認する。タスクの状態は 4 つ。UI 自動化を導入する（範囲は未決） | 未確認事項 U-03 |
| U-01 | 「PBR ライティングと影」と「空、時刻、SH9」を分け、作る順は「PBR ライティングと影」→「セルルック、スキニング、アニメーション」→「空、時刻、SH9」（依頼文による。未確認事項 U-01 のチェックは未記入。[K-29-02](../../未確定事項/エディタ/29_RenderingDebugger.md)） | 未確認事項 U-01 |
| U-14（1） | メッセージと型情報は C++ の 1 か所を正とし、C# 側はビルド時に生成する（D-ECS-05、Q-EDT-11 と同じ考え方）。なお、U-11 の未決事項に「Rendering Debugger の動的なスキーマの渡し方」があり、未決（[N-29-07](../../未確定事項/エディタ/29_RenderingDebugger.md)） | 未確認事項 U-14、U-11 |

## 4. 画面

02 の S-07、S-08、S-14 をそのまま写す。

### S-07 Rendering Debugger（Render Graph Viewer とパスの時間）

```text
+--------------------------------------------------------------------------------------+
| Rendering Debugger                                                                   |
| Camera [Main Camera v]   [Live | Paused]   [Capture (PIX)]   [Reset]                 |
+--------------------+-----------------------------------------------------------------+
| Display Stats      | Render Graph Viewer     [Filter passes]   [x] Show culled       |
| Render Graph     * |                                                                 |
| Memory             | Resource \ Pass Depth GBuf  Shdw  GTAO  SCGI  Light Post        |
| Volume             | Depth           W     R     .     R     R     R     .           |
| Material           | GBuffer0-3      .     W     .     R     R     R     .           |
| Lighting           | ShadowMap       .     .     W     .     .     R     .           |
| Toon               | AO (half)       .     .     .     W     .     R     .           |
| Post / TAA         | PatchCache      .     .     .     .     RW    .     .           |
| GI                 | GI (resolved)   .     .     .     .     W     R     .           |
|                    | SceneColor      .     .     .     .     .     W     R           |
|                    | Output          .     .     .     .     .     .     W           |
|                    | W write   R read   RW read-write   . not used                   |
|                    +-----------------------------------------------------------------+
|                    | Selected pass: SCGI Trace                                       |
|                    | Compute + RayQuery (DXR 1.1), indirect dispatch                 |
|                    | Reads: Patch Cache, TLAS, Sky SH   Writes: Patch Cache          |
|                    | Queue: Graphics (Async Compute later)                           |
|                    +-----------------------------------------------------------------+
|                    | Pass timings (GPU, average of 60 frames)                        |
|                    | Depth Prepass      0.21 ms  ##                                  |
|                    | GBuffer            0.85 ms  ########                            |
|                    | Shadow Maps        0.64 ms  ######                              |
|                    | Deferred Lighting  0.52 ms  #####                               |
|                    | Other passes       0.88 ms  #########                           |
|                    | Total              3.10 ms                                      |
+--------------------+-----------------------------------------------------------------+
```

- 左がパネル（タブ）の一覧。パネルとウィジェットはエンジン側で登録し、WPF が登録内容から組み立てる（D-DBG-02）。
- 上の行: 対象のカメラ、Live / Paused、Capture (PIX)（PIX キャプチャボタン（FR-DBG-08）を作ってから）、Reset。
- Render Graph Viewer: 行がリソース、列がパス。W / R / RW で読み書きを示すので、生存区間（最初に書くパスから最後に読むパスまで）が分かる。Show culled でカリングされたパスも出す。
- 図の列は簡略化している。SCGI の列は Allocate / Schedule / Trace / Evict / Resolve の 5 パスをまとめたもの。
- 下の段は、選んだパスの詳細と、パスごとの GPU 時間（60 フレームの平均）。
- 図は、Surface Cache GI ができたあとの例。Display Stats、パスごとの GPU 時間、Render Graph Viewer、GPU メモリ表示を作った時点では、その時点にある数個のパスだけが出る。
- 図の Async Compute は、Async Compute へのパス振り分け（FR-RG-08）を作ったあとのこと。

パネルと、一緒に作る機能:

| パネル | 内容 | 一緒に作る機能 |
|---|---|---|
| Display Stats | FPS、CPU / GPU のフレーム時間と履歴 | エディタの土台 |
| Render Graph | Render Graph Viewer とパスごとの GPU 時間 | エディタの土台 |
| Memory | D3D12MA の使用量と予算、エイリアスで減った量 | エディタの土台 |
| Volume | S-08 | Volume の Inspector |
| Material | Albedo / Normal / Smoothness / Metallic / Ambient Occlusion など | PBR ライティング |
| Lighting | ライティングのみ、CSM の分割など | PBR ライティング |
| Toon | シェーディングの段階、アウトラインだけの表示など | セルルック |
| Post / TAA | 露出のヒストグラム、モーションベクトル、TAA | Exposure（露出のヒストグラム）、TAA（モーションベクトル、TAA） |
| GI | S-14 | Surface Cache GI |

### S-08 Rendering Debugger: Volume パネル

```text
+--------------------------------------------------------------------------------------+
| Rendering Debugger > Volume                                                          |
| Camera [Main Camera v]     Component [Bloom v]                                       |
+--------------------------------------------------------------------------------------+
| Volumes affecting this camera (applied in priority order)                            |
|   Name             Mode      Priority   Weight   Influence                           |
|   Global Volume    Global    0          1.00     1.00                                |
|   Hall_Box         Local     10         1.00     0.36   (in blend range)             |
+--------------------------------------------------------------------------------------+
|   Parameter        Default    Global Volume    Hall_Box       Result                 |
|   Threshold        0.9        1.0   [x]        -     [ ]      1.0                    |
|   Intensity        0.0        0.6   [x]        1.2   [x]      0.816                  |
|   Scatter          0.7        -     [ ]        0.9   [x]      0.772                  |
|   Tint             #FFFFFF    -     [ ]        -     [ ]      #FFFFFF                |
+--------------------------------------------------------------------------------------+
```

- 上の表: 選んだカメラに影響している Volume を、適用する順（priority の昇順）に並べる。Influence はブレンドの係数 t（D-VOL-03）。
- 下の表: 選んだコンポーネントのパラメータごとに、既定値、各 Volume の値と override の有無、最終値を出す。
- 図の例では、Global Volume（t = 1）のあとに Hall_Box（t = 0.36）を適用する。Intensity は 0.6 + (1.2 − 0.6) × 0.36 = 0.816 になる。

### S-14 Rendering Debugger: GI パネル

```text
+--------------------------------------------------------------------------------------+
| Rendering Debugger > GI                                                              |
+--------------------------------------------------------------------------------------+
| Debug View   ( ) Off   ( ) GI Only   (o) Cell Index   ( ) Sample Count               |
|              ( ) Patch Age                                                           |
| [ ] Ray visualization (click a pixel in Scene View to draw the rays of its patch)    |
+--------------------------------------------------------------------------------------+
| Cell Index: one random color per cache cell (cell x normal direction)                |
| Size 64 m, 4 clipmap levels, cell 0.25 / 0.5 / 1 / 2 m                               |
+--------------------------------------------------------------------------------------+
| Hash Occupancy                                                                       |
| 100% |                                                                               |
|      |                                                                               |
|  50% |                                                                               |
|      |                  _________________________________                            |
|      |_________________/                                                             |
|   0% +------------------------------------------------------> frames                 |
| Patches 99,614 / 262,144   Allocate 0.12 ms   Trace 1.40 ms   Resolve 0.35 ms        |
+--------------------------------------------------------------------------------------+
```

- Debug View で表示を切り替える（GI Only、Cell Index、Sample Count、Patch Age）。Hash Occupancy は、容量不足に気づくためのグラフ。
- Ray visualization を ON にすると、Scene View でクリックした画素のパッチから出たレイを線で描く。

## 5. 他の仕様書への依存

- [11_RenderGraph](../描画/11_RenderGraph.md): FR-RG-05（PIX マーカーとタイムスタンプ）、FR-RG-06（Render Graph Viewer の元データ）。
- [12_描画](../描画/12_描画.md): Material / Lighting のデバッグ表示の元になる GBuffer、ライティング、CSM。
- [13_Volume](../描画/13_Volume.md): VolumeManager（Volume パネルの期待値）。
- [14_ポストプロセス](../描画/14_ポストプロセス.md): 露出のヒストグラム、TAA、モーションベクトル。
- [15_SurfaceCacheGI](../描画/15_SurfaceCacheGI.md): GI パネルの元データ（Hash Occupancy、Patch Age など）。
- [16_セルルックとスキニング](../キャラクター/16_セルルックとスキニング.md): トゥーン用パネルの元データ。
- [20_ECS](../基盤/20_ECS.md)、[21_通信と同期](21_通信と同期.md): パネルの登録内容の受け渡し、ウィジェットの変更のコマンド、統計の更新間隔。
- [22_エディタ共通](22_エディタ共通.md): 下段のタブ（Q-DBG-06）、Window メニュー。
- [23_SceneView](23_SceneView.md): Scene View の Debug の設定（FR-SV-08。Q-DBG-04 で共有）、ビューポート内の ImGui（D-ENG-08）。
- [30_LightingとGameView](30_LightingとGameView.md): Lighting ウィンドウ（FR-LGT-02 の「Rendering Debugger を開くボタン」と、表示の値の一致）。
- [40_検証](../品質/40_検証.md): 画像テスト、golden の承認、D-TST-04。
- [41_非機能](../品質/41_非機能.md): NFR-07（性能）。パスごとの予算は Rendering Debugger の計測を見て決める（Q-RND-01）。

## 6. 未確定事項

[未確定事項\29_RenderingDebugger.md](../../未確定事項/エディタ/29_RenderingDebugger.md)
