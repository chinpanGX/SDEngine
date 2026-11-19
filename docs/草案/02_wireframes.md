# 画面ワイヤー

| 項目 | 内容 |
|---|---|
| 版 | v0.5（2026-11-19） |
| 対象 | Unity 風エディタ（WPF）の画面 |
| 関連ファイル | [01_requirements.md](01_requirements.md)（機能要件）、[03_decisions.md](03_decisions.md)（確定事項）、[04_open_issues.md](04_open_issues.md)（未確定事項） |
| 見た目の参考 | [DX12エンジン エディタ ワイヤーフレーム](https://claude.ai/artifact/HLN1nCvjjvT2yUEp4bVsqV)（Dear ImGui 版として描いたもの。配置と要素は WPF 版でも同じ） |

## 0. 読み方

- 画面 ID は `S-xx`。01_requirements.md の「画面」列から参照する。
- ワイヤーは等幅フォントで見る。ラベルは Unity にそろえて英語で書く。
- 値は表示の例。数値が正しいかは各要件の受け入れ条件で確かめる。
- 描く側の区別: 特に書いていない部分は WPF のコントロール。`(engine draw)` と書いた部分は、ビューポートの中でランタイム（別プロセスの `Runtime.exe`。D-EDT-05）が描く（Dear ImGui / ImGuizmo）。この文書の「エンジン」はランタイムのこと。WPF の部品はビューポートの上に重ねられない（D-EDT-06）。

記号:

| 記号 | 意味 |
|---|---|
| `[x]` / `[ ]` | チェックボックスの ON / OFF |
| `[... v]` | ドロップダウン |
| `[====o--]` | スライダー |
| `(o)` | アセットを選ぶボタン（ドラッグ＆ドロップでも割り当てられる） |
| `(?)` / `(:)` | ヘルプ / ⋮ メニュー |
| `v` / `>` | 展開 / 折りたたみ |
| `*` | 名前の後ろなら未保存、ツリーやリストの行なら選択中 |
| `(M3)` など | そのマイルストーンで追加されるもの |

## 1. 画面一覧

| ID | 画面 | 時期 | 主な要件 |
|---|---|---|---|
| S-01 | メインウィンドウ（既定レイアウト） | P1（M2） | FR-EDT-04〜10、FR-HIE、FR-SV、FR-TIME-01、FR-TIME-02 |
| S-02 | Inspector: Global Volume と Add Override | P1（M4-02） | FR-INS-06、FR-INS-07 |
| S-03 | Inspector: Directional Light と Add Component | P1（M2） | FR-INS-01〜05 |
| S-04 | 作成メニューとドラッグ＆ドロップでの配置 | P1（M2） | FR-HIE-03、FR-HIE-04、FR-PLC-01〜03 |
| S-05 | Scene View の表示と操作 | P1（M2） | FR-SV-01〜08、FR-PLC-04 |
| S-06 | Project と Console | P1（M2） | FR-PRJ-01〜04、FR-PRJ-07、FR-CON-01 |
| S-07 | Rendering Debugger（Render Graph Viewer とパスの時間） | P1（M2）。パネルは順に追加 | FR-DBG-01〜05、FR-DBG-07〜10 |
| S-08 | Rendering Debugger: Volume パネル | P1（M4-02） | FR-DBG-06 |
| S-09 | Inspector: Material（Lit） | M3 | FR-INS-08 |
| S-10 | Inspector: Render Pipeline Asset | M3 | FR-INS-09 |
| S-11 | Inspector: MToon とボーンのポーズ付け | M3.5 | FR-TOON-05〜07 |
| S-12 | Game View | M4 | FR-GV-01 |
| S-13 | Lighting ウィンドウ | M6 | FR-LGT-01〜03 |
| S-14 | Rendering Debugger: GI パネル | M6 | FR-DBG-11 |
| S-15 | ランタイムが止まったときの Scene View | P1（M2） | FR-EDT-13、FR-EDT-15、FR-EDT-16 |
| S-16 | Inspector: Time Of Day と Animator | M3、M3.5 | FR-TOD-01、FR-ANIM-02 |

計画書 v0.1 の付録 A との対応: 画面 01 → S-01、02 → S-02、03 → S-03、04 → S-13 と S-14、05 → S-07。

## S-01 メインウィンドウ（既定レイアウト）

```text
+--------------------------------------------------------------------------------------+
| File  Edit  Assets  GameObject  Component  Window  Help                              |
| [Hand][Move][Rotate][Scale]  [Pivot/Center] [Global/Local]  [>] [||] [>|] [Layers v] |
+-------------------+---------------------------------------------+--------------------+
| Hierarchy         | [Scene] [Game]                              | Inspector          |
| [+ v] [Search   ] | Shaded v | Gizmos v | Snap 0.25 v | Stats   | [x] Global Volume  |
| v SampleScene *   | +-----------------------------------------+ | Tag v    Layer v   |
|     Main Camera   | | FPS 120  GPU 3.10 ms     (engine draw)  | | > Transform        |
|     Dir. Light    | |                                         | | v [x] Volume       |
|   v Environment   | |   (sun)            (camera)             | |   Mode   Global v  |
|       Floor       | |              +----------+               | |   Weight ====o 1   |
|       Cube        | |              |   Cube   | <- outline    | |   Priority 0       |
|     Global Volume | |              +----------+   gizmo       | |   Profile (o)[New] |
|                   | |  . . . . . . . . grid . . . . . . . . . | |  v [x] Vignette    |
|                   | +-----------------------------------------+ |    ALL  NONE       |
+-------------------+---------------------------------------------+    [x] Intensity   |
| [Project] [Console] [Rendering Debugger]                        |  [ Add Override ]  |
| Assets > Scenes                                                 | [ Add Component ]  |
| [scene] [profile] [material] [texture] [mesh]                   |                    |
+-----------------------------------------------------------------+--------------------+
| Lit.hlsl compiled   Runtime: Connected   GPU 3.10 ms   CPU 1.20 ms   Debug Layer ON  |
+--------------------------------------------------------------------------------------+
```

- 配置は Unity の既定レイアウトと同じ（D-EDT-08）。左に Hierarchy、中央に Scene / Game、右に Inspector、下に Project / Console / Rendering Debugger のタブ、最下段にステータスバー。
- ツールバー: Hand / Move / Rotate / Scale（Q / W / E / R）、Pivot / Center、Global / Local、Layers。`[>] [||] [>|]` は再生、一時停止、コマ送り（FR-TIME-01、FR-TIME-02、D-EDT-14）。再生中の変化は、停止すると元に戻る。
- Hierarchy の `[+ v]` は作成メニュー（S-04）。その右が検索欄（FR-HIE-06）。名前の一部か、`t:Light` のような種類で絞り込む。
- Scene View のツールバー（Shaded、Gizmos、Snap、Stats）は WPF。Shaded の切替は M3 から（FR-SV-08）。ビューポートの中（Stats、アイコン、ギズモ、グリッド、選択アウトライン）はエンジンが描く。
- Game タブは M4 から（S-12）。
- Rendering Debugger を下段のタブに置くのは案（Q-DBG-06）。Window メニューから別ウィンドウとしても開ける。
- ステータスバー: 左に最新のログ、中央にランタイムとの接続状態（Connected / Connecting / Stopped。FR-EDT-13）、右に GPU / CPU 時間と Debug Layer の状態。ランタイムが止まったときは S-15。
- 選択は Hierarchy・Scene View・Inspector で共有する（FR-EDT-10）。

## S-02 Inspector: Global Volume と Add Override

```text
+--------------------------------------------------------------+
| Inspector                                                    |
+--------------------------------------------------------------+
| [x] Global Volume                                 [ ] Static |
| Tag [Untagged v]              Layer [Default v]              |
+--------------------------------------------------------------+
| > Transform                                         (?) (:)  |
| v [x] Volume                                        (?) (:)  |
|   Mode        [Global                    v]                  |
|   Weight      [===================o]  1                      |
|   Priority    [0                         ]                   |
|   Profile     [Global Volume Profile  (o)]  [New] [Clone]    |
|  +--------------------------------------------------------+  |
|  | v [x] Tonemapping                            (?)  (:)  |  |
|  |   ALL  NONE                                            |  |
|  |   [x] Mode            [ACES 2.0              v]        |  |
|  | v [x] Bloom                                  (?)  (:)  |  |
|  |   ALL  NONE                                            |  |
|  |   [x] Threshold       [1.0       ]                     |  |
|  |   [x] Intensity       [0.6       ]                     |  |
|  |   [ ] Scatter         [==========o----]  0.7           |  |
|  |   [ ] Tint            [#FFFFFF        ]                |  |
|  |   [ ] Clamp           [65472     ]                     |  |
|  |   [ ] High Quality Filtering    [ ]                    |  |
|  |   [ ] Dirt Texture    [None (Texture)     (o)]         |  |
|  |   [ ] Dirt Intensity  [0         ]                     |  |
|  | > [x] Vignette                               (?)  (:)  |  |
|  | > [x] Color Adjustments                      (?)  (:)  |  |
|  | > [x] Surface Cache Global Illumination      (?)  (:)  |  |
|  |                                                        |  |
|  |              [      Add Override      ]                |  |
|  +--------------------------------------------------------+  |
|                                                              |
|               [      Add Component      ]                    |
+--------------------------------------------------------------+
```

Add Override のポップアップ（左がカテゴリ、右が Post-processing を開いたところ）:

```text
+----------------------------+  +------------------------------------------+
| [ Search overrides       ] |  | < Post-processing                        |
+----------------------------+  +------------------------------------------+
| Post-processing          > |  |   Bloom                         (added)  |
| Lighting                 > |  |   Channel Mixer                          |
| Sky                      > |  |   Chromatic Aberration                   |
| Exposure                 > |  |   Color Adjustments             (added)  |
+----------------------------+  |   Color Curves                           |
                                |   Color Lookup                           |
                                |   Depth Of Field                         |
                                |   Film Grain                             |
                                |   Lens Distortion                        |
                                |   Lift Gamma Gain                        |
                                |   Motion Blur                            |
                                |   Panini Projection                      |
                                |   Screen Space Lens Flare                |
                                |   Shadows Midtones Highlights            |
                                |   Split Toning                           |
                                |   Tonemapping                   (added)  |
                                |   Vignette                      (added)  |
                                |   White Balance                          |
                                +------------------------------------------+
```

- 各オーバーライドは折りたたみヘッダ。左に active のチェック、右に (?) と (:)。(:) の中身は Reset と Remove（Copy / Paste Settings は作らない。D-VOL-09）。
- ALL / NONE で、そのオーバーライドの override チェックをまとめて ON / OFF する。
- 各行は「override チェック ｜ ラベル ｜ 値」。チェックが外れた行はラベルを灰色にし、値を編集できなくする。
- Profile は共有アセット。変更はアセットに保存され、同じ Profile を使う別シーンにも反映される（D-VOL-07）。
- Add Override は検索付きのポップアップ。追加済みの型は (added) と灰色で示す。カテゴリの中身は下の表。

| カテゴリ | 中身 |
|---|---|
| Post-processing | URP 6.7 の 18 種（D-PP-05 の表） |
| Lighting | Screen Space Ambient Occlusion（M5）、Screen Space Reflection（M5）、Surface Cache Global Illumination（M6） |
| Sky | Physically Based Sky（M3） |
| Exposure | Exposure（M4-05） |

- 図は M6 以降の例。Phase 1（M4-02）の時点で選べるのは、テスト用のダミーオーバーライド 2 種だけ（FR-VOL-03）。

## S-03 Inspector: Directional Light と Add Component

```text
+--------------------------------------------------------------+
| Inspector                                                    |
+--------------------------------------------------------------+
| [x] Directional Light                             [ ] Static |
| Tag [Untagged v]              Layer [Default v]              |
+--------------------------------------------------------------+
| v Transform                                         (?) (:)  |
|   Position    X [0      ]  Y [3      ]  Z [0      ]          |
|   Rotation    X [50     ]  Y [-30    ]  Z [0      ]          |
|   Scale       X [1      ]  Y [1      ]  Z [1      ]          |
| v [x] Light                                         (?) (:)  |
|   Type        [Directional               v]                  |
|   Color       [#FFF4E5                    ]                  |
|   Intensity   [100000          ]  lux                        |
|   Shadows     [Soft                      v]                  |
|                                                              |
|               [      Add Component      ]                    |
+--------------------------------------------------------------+
```

Add Component のポップアップ（Rendering を開いたところ）:

```text
+------------------------------------------+
| [ Search components                    ] |
| < Rendering                              |
+------------------------------------------+
|   Camera                                 |
|   Light                          (added) |
|   Mesh Renderer                          |
|   Skinned Mesh Renderer           (M3.5) |
|   Volume                                 |
|   Reflection Probe                  (M3) |
+------------------------------------------+
```

- ヘッダ: Active、名前、Static、Tag、Layer（FR-INS-01）。Static と Tag / Layer の使い道は Q-PLC-04、Q-PLC-05。
- Transform の XYZ は軸ラベル付きの数値欄。
- Light の Intensity は物理単位（Directional は lux、Point / Spot は lm / cd。D-CNV-04）。Type によって単位と項目（Range、Spot Angle など）が変わる。
- Add Component は検索とカテゴリ付き。追加済みのものは (added) と灰色。Skinned Mesh Renderer は M3.5、Reflection Probe は M3 から。

## S-04 作成メニューとドラッグ＆ドロップでの配置

作成メニュー（Hierarchy の右クリック、またはメニューバーの GameObject）:

```text
+--------------------------------+
| Create Empty                   |
| 3D Object                    > |
| Light                        > |
| Camera                         |
| Volume                       > |
+--------------------------------+
| Rename                      F2 |
| Duplicate               Ctrl+D |
| Delete                     Del |
+--------------------------------+
```

| メニュー | サブメニュー |
|---|---|
| 3D Object | Cube / Sphere / Plane（エンジンに内蔵するプリミティブ。FR-PLC-03） |
| Light | Directional / Point / Spot |
| Volume | Global Volume / Box Volume / Sphere Volume |

- メニューで作ったものは Scene View の注視点に置く（FR-PLC-01）。
- Rename（F2）、Duplicate（Ctrl+D）、Delete（Del）はすべて Undo できる。

ドラッグ＆ドロップでの配置:

```text
 Project                          Scene View
+--------------------+           +--------------------------------------------+
| > Models           |           |                                            |
|   [Sponza.gltf]    |---drag--->|            (cursor)                        |
|   [Avatar.vrm]     |           |               |  depth under the cursor    |
+--------------------+           |               v                            |
                                 |  ==========[ placed here ]========= floor  |
                                 |                                            |
                                 +--------------------------------------------+
```

- Project のモデル（glTF。M3.5 からは VRM も）を Scene View にドラッグすると、カーソルの下の面に置く。位置は深度から求める（FR-PLC-02）。何も無い所では注視点までの距離に置く。
- glTF のノード階層は、エンティティの親子として Hierarchy に並ぶ。
- Hierarchy にドロップしても作れる。

## S-05 Scene View の表示と操作

```text
+--------------------------------------------------------------------------+
| Shaded v | Debug: Lit v | Gizmos v | Snap 0.25 v | Stats   [WPF]         |
+--------------------------------------------------------------------------+
| +----------------+                                                       |
| | FPS   120      |                             (engine draw: ImGui)      |
| | CPU   1.20 ms  |                                                       |
| | GPU   3.10 ms  |                                                       |
| +----------------+                                                       |
|        (sun)                           Y                                 |
|                                        |                                 |
|                              +---------+---------+                       |
|     (camera)                 | Cube (selected)   |---- X                 |
|                              +---------+---------+                       |
|                                       /                                  |
|                                      Z                                   |
|    +- - - - - - - - - - - - - - - - - - - - - - - - - - +                |
|    :  Local Volume (Box)        blend distance          :                |
|    +- - - - - - - - - - - - - - - - - - - - - - - - - - +                |
|  . . . . . . . . . . . . . . . grid . . . . . . . . . . . . . . . .      |
+--------------------------------------------------------------------------+
```

| 操作 | 内容 |
|---|---|
| 右ドラッグ ＋ WASD | 飛び回る（右ドラッグ中は Q / E で下 / 上） |
| Alt ＋ 左ドラッグ | 注視点を中心に回る |
| 中ボタンのドラッグ | パン |
| ホイール | ズーム |
| F | 選択物にフォーカス |
| 左クリック | 選択（ID バッファ）。Ctrl / Shift で追加選択 |
| W / E / R | 移動 / 回転 / 拡大のギズモ |
| Ctrl ＋ ギズモのドラッグ | グリッドスナップ（刻みはツールバーの Snap で選ぶ） |

- 一番上の行（Shaded、Debug、Gizmos、Snap、Stats）は WPF のツールバー。Shaded と Debug の切替は M3 から（FR-SV-08）。
- 枠の中はすべてエンジンが描く: Stats（左上）、ライトとカメラのアイコン（クリックで選べる）、ギズモ、選択アウトライン、グリッド、Local Volume の形状とブレンド距離（M4-02）。
- ショートカットはビューポートにフォーカスがあっても効く（FR-EDT-07。仕組みは Q-VP-01）。

## S-06 Project と Console

Project:

```text
+--------------------------------------------------------------------------------------+
| [Project] [Console] [Rendering Debugger]                                             |
+-------------------------+------------------------------------------------------------+
| v Assets                | Assets > Profiles   [Search           ] [+ Create v]       |
|   > Scenes              |                                                            |
|   v Profiles            | [profile]          [profile]          [profile]            |
|   > Materials           | GlobalVolume       Interior           Hall_Box             |
|   > Models              |                                                            |
|   > Textures            |                                                            |
|   > Shaders             |                                                            |
+-------------------------+------------------------------------------------------------+
```

- 左がフォルダツリー、右が選んだフォルダの中身。上にパンくず、検索欄、Create（Scene / Volume Profile / Material）。検索すると、フォルダをまたいで一致したアセットを出す（FR-PRJ-07）。
- アセットは Scene View、Hierarchy、Inspector のアセットフィールドへドラッグできる。
- 外部での追加・変更・削除は自動で反映する（FR-PRJ-03）。サムネイルは作らない（D-SCOPE-11）。

Console:

```text
+--------------------------------------------------------------------------------------+
| [Clear] [Collapse]                                          [i 12]  [! 3]  [x 1]     |
+--------------------------------------------------------------------------------------+
| i  12:01:03  Agility SDK loaded: D3D12SDKVersion = 620                               |
| i  12:01:04  Scene loaded: SampleScene                                               |
| !  12:02:10  Brick_Normal.png: imported as sRGB, expected linear                     |
| x  12:03:44  Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'           |
+--------------------------------------------------------------------------------------+
| Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'                        |
|     float3 c = albedo2 * light;                                                      |
|                ^                                                                     |
+--------------------------------------------------------------------------------------+
```

- 上の行: Clear、Collapse、種類ごとの件数（押すとその種類だけに絞る）。
- 一覧で選んだログの詳細を下に出す。シェーダのコンパイルエラーもここに出る（FR-EDT-12）。
- スタックトレースからソースを開く機能は作らない（D-SCOPE-13）。

## S-07 Rendering Debugger（Render Graph Viewer とパスの時間）

```text
+--------------------------------------------------------------------------------------+
| Rendering Debugger                                                                   |
| Camera [Main Camera v]   [Live | Paused]   [Capture (PIX)]   [Reset]                 |
+--------------------+-----------------------------------------------------------------+
| Display Stats      | Render Graph Viewer     [Filter passes]   [x] Show culled       |
| Render Graph     * |                                                                 |
| Memory             | Resource \ Pass Depth GBuf  Shdw  GTAO  SCGI  Light Post        |
| Volume             | Depth           W     R     .     R     R     R     .           |
| Material      (M3) | GBuffer0-3      .     W     .     R     R     R     .           |
| Lighting      (M3) | ShadowMap       .     .     W     .     .     R     .           |
| Toon        (M3.5) | AO (half)       .     .     .     W     .     R     .           |
| Post / TAA  (M4-5) | PatchCache      .     .     .     .     RW    .     .           |
| GI            (M6) | GI (resolved)   .     .     .     .     W     R     .           |
|                    | SceneColor      .     .     .     .     .     W     R           |
|                    | Output          .     .     .     .     .     .     W           |
|                    | W write   R read   RW read-write   . not used                   |
|                    +-----------------------------------------------------------------+
|                    | Selected pass: SCGI Trace                                       |
|                    | Compute + RayQuery (DXR 1.1), indirect dispatch                 |
|                    | Reads: Patch Cache, TLAS, Sky SH   Writes: Patch Cache          |
|                    | Queue: Graphics (Async Compute in M7)                           |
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
- 上の行: 対象のカメラ、Live / Paused、Capture (PIX)（M3 から）、Reset。
- Render Graph Viewer: 行がリソース、列がパス。W / R / RW で読み書きを示すので、生存区間（最初に書くパスから最後に読むパスまで）が分かる。Show culled でカリングされたパスも出す。
- 図の列は簡略化している。SCGI の列は Allocate / Schedule / Trace / Evict / Resolve の 5 パスをまとめたもの。
- 下の段は、選んだパスの詳細と、パスごとの GPU 時間（60 フレームの平均）。
- 図は M6 以降の例。Phase 1（M2）では、その時点にある数個のパスだけが出る。

パネルと追加する時期:

| パネル | 内容 | 時期 |
|---|---|---|
| Display Stats | FPS、CPU / GPU のフレーム時間と履歴 | P1（M2） |
| Render Graph | Render Graph Viewer とパスごとの GPU 時間 | P1（M2） |
| Memory | D3D12MA の使用量と予算、エイリアスで減った量 | P1（M2） |
| Volume | S-08 | P1（M4-02） |
| Material | Albedo / Normal / Smoothness / Metallic / Ambient Occlusion など | M3 |
| Lighting | ライティングのみ、CSM の分割など | M3 |
| Toon | シェーディングの段階、アウトラインだけの表示など | M3.5 |
| Post / TAA | 露出のヒストグラム（M4-05）、モーションベクトル、TAA（M5） | M4〜M5 |
| GI | S-14 | M6 |

## S-08 Rendering Debugger: Volume パネル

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

## S-09 Inspector: Material（Lit）

```text
+--------------------------------------------------------------+
| Floor_Lit (Material)                                         |
| Shader  [Lit                          v]                     |
+--------------------------------------------------------------+
| v Surface Options                                            |
|   Surface Type       [Opaque            v]                   |
|   Alpha Clipping     [ ]                                     |
|   Double Sided       [ ]                                     |
| v Surface Inputs                                             |
|   Base Map           (o)  [#FFFFFF  ]                        |
|   Metallic Map       (o)  [o---------------]  0.0            |
|   Smoothness         [=========o------]  0.5                 |
|   Normal Map         (o)  [1.0      ]                        |
|   Occlusion Map      (o)  [1.0      ]                        |
|   Emission           [ ]  (o)  [#000000  ] HDR               |
+--------------------------------------------------------------+
```

- 項目名は URP の Lit にそろえる。Project でマテリアルを選んだときも、Mesh Renderer から開いたときも同じ表示（FR-INS-08）。
- 入力は D-RND-03 の Lit マテリアル（Base Color / Metallic / Smoothness / Normal / Occlusion / Emission）。

## S-10 Inspector: Render Pipeline Asset

```text
+--------------------------------------------------------------+
| DefaultPipeline (Render Pipeline Asset)                      |
+--------------------------------------------------------------+
| v Rendering                                                  |
|   Rendering Path        [Deferred              v]            |
|   Depth Priming         [x]                                  |
| v Quality                                                    |
|   HDR                   [x]                                  |
|   Render Scale          [==============o]  1.0               |
|   Upscaler Priority     (M7)                                 |
| v Shadows                                                    |
|   Max Distance          [150      ]  m                       |
|   Cascade Count         [4        ]                          |
|   Resolution            [2048                  v]            |
| v Post-processing                                            |
|   Grading Mode          [High Dynamic Range    v]            |
|   LUT Size              [32       ]                          |
| v Renderer Features                                          |
|   [x] Toon (MToon)                         (M3.5)            |
|   [x] Surface Cache GI                       (M6)            |
|   [ Add Renderer Feature ]                                   |
+--------------------------------------------------------------+
```

- URP Asset に相当するアセット。Renderer Features の一覧に、トゥーン（M3.5）と SCGI（M6）の RenderFeature が並ぶ（D-RG-05）。
- 値は例。Upscaler Priority は M7（D-RND-08）。

## S-11 Inspector: MToon とボーンのポーズ付け

MToon マテリアルの Inspector:

```text
+--------------------------------------------------------------+
| Body_Skin (Material)                                         |
| Shader  [MToon                        v]                     |
+--------------------------------------------------------------+
| v Rendering                                                  |
|   Alpha Mode            [Opaque        v]   Cutoff [0.5 ]    |
|   Double Sided          [ ]                                  |
|   Transparent ZWrite    [ ]   Render Queue Offset [0  ]      |
| v Lighting                                                   |
|   Lit Color             (o)  [#FFFFFF  ]                     |
|   Shade Color           (o)  [#C8A0A0  ]                     |
|   Shading Shift         (o)  [-------o-------]  0.0          |
|   Shading Toony         [=============o-]  0.9               |
|   Normal Map            (o)  [1.0      ]                     |
| v Global Illumination                                        |
|   GI Equalization       [=============o-]  0.9               |
| v Emission                                                   |
|   Emission              (o)  [#000000  ]                     |
| v Rim                                                        |
|   MatCap                (o)  [#FFFFFF  ]                     |
|   Parametric Rim Color  [#000000  ]                          |
|   Rim Fresnel Power     [5.0  ]    Rim Lift  [0.0  ]         |
|   Rim Multiply Texture  (o)                                  |
|   Rim Lighting Mix      [===============o]  1.0              |
| v Outline                                                    |
|   Width Mode            [Screen Coordinates  v]              |
|   Width                 (o)  [0.002    ]                     |
|   Color                 [#000000  ]                          |
|   Lighting Mix          [===============o]  1.0              |
| > UV Animation                                 (later)       |
+--------------------------------------------------------------+
```

- 項目は `VRMC_materials_mtoon` 1.0 の仕様にそろえる（下の表）。Shade Color などの値は表示の例で、既定値は表の右の列。
- UV Animation は後回しの候補（Q-TOON-03）。

| 表示名 | 仕様の項目 | 既定値 |
|---|---|---|
| Alpha Mode / Cutoff / Double Sided | glTF の alphaMode / alphaCutoff / doubleSided | OPAQUE / 0.5 / false |
| Transparent ZWrite | transparentWithZWrite | false |
| Render Queue Offset | renderQueueOffsetNumber | 0 |
| Lit Color | pbrMetallicRoughness.baseColorFactor / baseColorTexture | — |
| Shade Color | shadeColorFactor / shadeMultiplyTexture | [0, 0, 0] |
| Shading Shift | shadingShiftFactor / shadingShiftTexture | 0.0 |
| Shading Toony | shadingToonyFactor | 0.9 |
| Normal Map | normalTexture | — |
| GI Equalization | giEqualizationFactor | 0.9 |
| Emission | emissiveFactor / emissiveTexture | — |
| MatCap | matcapFactor / matcapTexture | [1, 1, 1] |
| Parametric Rim Color | parametricRimColorFactor | [0, 0, 0] |
| Rim Fresnel Power | parametricRimFresnelPowerFactor | 5.0 |
| Rim Lift | parametricRimLiftFactor | 0.0 |
| Rim Multiply Texture | rimMultiplyTexture | — |
| Rim Lighting Mix | rimLightingMixFactor | 1.0 |
| Outline Width Mode | outlineWidthMode（none / worldCoordinates / screenCoordinates） | none |
| Outline Width | outlineWidthFactor / outlineWidthMultiplyTexture | 0.0 |
| Outline Color | outlineColorFactor | [0, 0, 0] |
| Outline Lighting Mix | outlineLightingMixFactor | 1.0 |
| UV Animation | uvAnimationMaskTexture、uvAnimationScrollXSpeedFactor、uvAnimationScrollYSpeedFactor、uvAnimationRotationSpeedFactor | 速度は 0.0 |

ボーンのポーズ付け（Hierarchy）:

```text
+----------------------------------+
| Hierarchy                        |
+----------------------------------+
| v ToonTest *                     |
|     Main Camera                  |
|     Directional Light            |
|   v Avatar (VRM)                 |
|       Body   [Skinned Mesh]      |
|       Face   [Skinned Mesh]      |
|       Hair   [Skinned Mesh]      |
|     v Root                       |
|       v Hips                     |
|         v Spine                  |
|           v Chest                |
|             > Neck               |
|             v LeftShoulder       |
|               v LeftUpperArm *   |
|                 > LeftLowerArm   |
|             > RightShoulder      |
|         > LeftUpperLeg           |
|         > RightUpperLeg          |
|     Global Volume                |
+----------------------------------+
```

- VRM を置くと、メッシュ（Skinned Mesh Renderer）とボーンが Hierarchy に並ぶ。
- ボーン（図の `*`）を選び、回転ギズモ（E）でポーズを付ける。ポーズはシーンに保存され、Undo できる（FR-TOON-06）。
- ボーンを Scene View に表示してクリックで選ぶ機能は作らない（D-SCOPE-13）。ボーンは Hierarchy から選ぶ。

## S-12 Game View

```text
+--------------------------------------------------------------------------+
| [Scene] [Game]                                                           |
| Camera [Main Camera v]  Aspect [16:9 v]  Res [1920x1080 v]  [Stats]      |
+--------------------------------------------------------------------------+
|                                                                          |
|        main camera output (post-processing and tonemapping applied)      |
|                                                                          |
|                    +-------------------------------+                     |
|                    | Stats   FPS 120   GPU 4.20 ms |                     |
|                    +-------------------------------+                     |
|                                                                          |
+--------------------------------------------------------------------------+
```

- メインカメラの出力を、ポストプロセス込みで出す。Camera、Aspect、Res（解像度）、Stats（FR-GV-01）。
- Game View は最終の見た目を確かめる画面として使う。再生中（FR-TIME-02）の動きもここで見られる。

## S-13 Lighting ウィンドウ

```text
+--------------------------------------------------------------+
| Lighting                                                     |
+--------------------------------------------------------------+
| v Environment                                                |
|   Sky                     [Physically Based Sky  v]          |
|   Sun Source              [Directional Light   (o)]          |
|   Environment Intensity   [=========o-----]  1.0             |
|   Reflection Intensity    [=========o-----]  1.0             |
| v Realtime GI: Surface Cache                                 |
|   Renderer Feature        Enabled                            |
|   Hash Occupancy          [######----------]  38 %           |
|   Patches                 99,614 / 262,144                   |
|   Allocate 0.12 ms   Trace 1.40 ms   Resolve 0.35 ms         |
|   [ Reset Cache ]   [ Open Rendering Debugger ]              |
| v Active Override                                            |
|   Surface Cache Global Illumination from: Global Volume      |
|   State Enabled   Intensity 1.0   Quality Medium             |
|   Size 64 m   Sample Count 4   Temporal Smoothing 0.9        |
|   [ Edit in Inspector ]                                      |
+--------------------------------------------------------------+
```

- Environment: Sky の種類（Physically Based Sky / Cubemap / Color）、Sun Source、Environment Intensity、Reflection Intensity。
- Realtime GI: Surface Cache の状態と統計。デバッグ表示は Rendering Debugger の GI パネルにまとめたので、ここには置かない（D-GI-09）。
- Active Override: ブレンド後の SCGI の値と、どの Volume から来たか。Edit in Inspector でその Volume を選ぶ。
- ベイクの機能は持たない（D-GI-10）。

## S-14 Rendering Debugger: GI パネル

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

## S-15 ランタイムが止まったときの Scene View

```text
+ [Scene] [Game] ---------------------------+
| Shaded v | Gizmos v | Snap 0.25 v | Stats |
| +---------------------------------------+ |
| |                                       | |
| |        Runtime stopped                | |
| |        (exit code 0xC0000005)         | |
| |                                       | |
| |        [ Restart Runtime ]            | |
| |                                       | |
| +---------------------------------------+ |
+-------------------------------------------+
| Runtime: Stopped   [Restart]              |
+-------------------------------------------+
```

- ランタイムが落ちても、エディタは動き続ける。Hierarchy と Inspector での編集、保存、Undo はそのまま使える（FR-EDT-15）。
- この表示は WPF が描く（ランタイムの絵が無いので、ビューポートの場所をエディタが使える）。
- `[ Restart Runtime ]` でランタイムを起動し直し、シーン全体を送り直す。ステータスバーの `[Restart]` も同じ動き。
- 版が合わなくてつなげないときは、同じ場所に理由を出す（例: `Runtime version mismatch. Rebuild Runtime.`。FR-EDT-16）。
- つないでいる途中はステータスバーに `Runtime: Connecting` と出す。

## S-16 Inspector: Time Of Day と Animator

```text
+--------------------------------------------------------------+
| Inspector                                                    |
+--------------------------------------------------------------+
| v [x] Time Of Day                                   (?) (:)  |
|   Time          [=========o---------]  0.5                   |
|   Day Length    [120      ]  sec                             |
|   Sun Source    [Directional Light   (o)]                    |
+--------------------------------------------------------------+
| v [x] Animator                                      (?) (:)  |
|   Clip          [Walk.vrma           (o)]                    |
|   Speed         [1.0      ]                                  |
|   Loop          [x]                                          |
+--------------------------------------------------------------+
```

- 図は 2 つのコンポーネントを並べて示したもの。Time Of Day はシーンに 1 つ置き、Animator はキャラクターに付ける。
- Time は 0〜1 のスライダー（D-TOD-01）。0.0 が真夜中、0.5 が南中。停止中に動かすと、空と影がすぐ変わる。再生中は自動で進み、スライダーも動く（Q-TOD-06）。
- Day Length は、再生中に Time が 0 から 1 まで進むのにかかる秒数。
- Sun Source は、時刻で向きを変える Directional Light。
- Animator は再生中だけ動く。停止中は、シーンに保存したポーズを出す（Q-ANIM-04）。
- Time Of Day は M3、Animator は M3.5 から。

## 2. 画面のつながり

- 選択: Hierarchy、Scene View、Inspector は同じ選択を見る。どこで選んでも、ほかの 2 つに反映する（FR-EDT-10）。
- ドラッグ＆ドロップ: Project → Scene View（面に置く）、Project → Hierarchy（作る）、Project → Inspector のアセットフィールド（割り当てる）、Hierarchy の中（親子と順番を変える）。
- 編集の流れ: エディタ（WPF）は編集を自分のデータに反映して Undo に積み、変更をメッセージでランタイムに送る。ランタイムは ECS のワールドに反映して描く。ギズモのドラッグなど、ランタイムの中で起きた操作はエディタに返し、エディタが自分のデータに反映する（D-EDT-03、D-EDT-04、Q-EDT-14）。

```text
 Editor.exe (WPF, C#)                         Runtime.exe (C++)
+-------------------------+                  +------------------------------+
| Inspector ViewModel     |                  | command queue                |
| apply to editor data    |-- change (TCP) ->| apply to ECS world -> draw   |
| push to Undo            |                  |                              |
+-------------------------+                  +------------------------------+
             ^                                               |
             |   event (Log, Stats, Picked, GizmoDrag)       |
             +-----------------------------------------------+
```

- Undo / Redo（Ctrl+Z / Ctrl+Y）は、どのパネルにフォーカスがあっても効き、エディタ側の Undo を呼ぶ（D-EDT-10）。
