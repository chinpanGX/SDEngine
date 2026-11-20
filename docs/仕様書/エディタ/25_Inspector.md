# 25 Inspector

| 項目 | 内容 |
|---|---|
| 対象 | エディタ（Editor.exe、WPF）の Inspector パネル（FR-INS-01〜10）。Volume の Inspector、Add Component、コンポーネントのヘッダ、型情報からの自動表示 |
| 状態 | 一部未確定（見た目の受け入れ条件、型情報の細目、Tag / Layer の中身ほか。詳細は[未確定事項](../../未確定事項/エディタ/25_Inspector.md)） |
| 版 | v0.1（2026-11-20: マイルストーンの表記をなくした） |
| 作成日 | 2026-11-20 |
| 出典 | docs/草案/01_requirements.md §12（FR-INS）、03_decisions.md（D-VOL-07、D-VOL-09、D-VOL-10、D-CNV-04、D-RND-03、D-SCOPE-11、D-SCOPE-13、D-EDT-03、D-EDT-10）、04_open_issues.md と 06_confirmed_requirements.md §3.2（Q-EDT-11、Q-EDT-12、Q-PLC-04、Q-PLC-05）、未確認事項.md（U-02、U-03、U-11、U-12）、02_wireframes.md（S-02、S-03、S-09、S-10） |

## 1. 目的と範囲

目的: 選択したエンティティ（またはアセット）のコンポーネントを、型情報から組み立てた画面で表示・編集する（Unity の Inspector と同じ操作感）。Volume のオーバーライドの追加・編集もここで行う。

作る:

- ヘッダ（Active、名前、Static、Tag、Layer）とコンポーネントごとの折りたたみヘッダ、2 列のプロパティ行（FR-INS-01、02）
- 型情報からの自動表示（FR-INS-03）。Add Component（FR-INS-04）
- Transform、Light、Camera、Mesh Renderer の表示（FR-INS-05）
- Volume の Inspector（FR-INS-06）、アセット参照のフィールド（FR-INS-07）
- Material（Lit）、Render Pipeline Asset の Inspector（FR-INS-08、09）
- カーブエディタ（FR-INS-10）

この仕様書で扱わない（別の仕様書が扱う）: MToon マテリアルの Inspector（FR-TOON-07。[16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md)、S-11）、Time Of Day と Animator の Inspector（FR-TOD-01、FR-ANIM-02。[17_アニメーションと時刻.md](../キャラクター/17_アニメーションと時刻.md)、S-16）。

作らない（出典: D-SCOPE-11、D-SCOPE-13、01_requirements.md §20）:

- 複数選択での同時編集、Inspector のロック、サムネイル、自動保存（D-SCOPE-11）
- コンポーネントのコピー / ペースト（Volume の Copy / Paste Settings を含む）、Show Additional Properties、インポート設定の編集、Project Settings（D-SCOPE-13）

## 2. 要件

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Inspector のヘッダ | ヘッダ: Active、名前、Static、Tag、Layer | 必須 | ViewModel テスト | 01 FR-INS-01 | FR-INS-01 |
| コンポーネントの折りたたみヘッダと行 | コンポーネントごとの折りたたみヘッダ（有効チェック、ヘルプ、⋮ メニューの Reset / Remove）と、2 列のプロパティ行 | 必須 | ViewModel テスト | 01 FR-INS-02 | FR-INS-02 |
| 型情報からの自動表示 | 型情報からの自動表示: int / float / bool / enum / Vector2〜4 / Color（HDR）/ 文字列 / アセット参照。Range / Min / Header / Tooltip / HideInInspector に対応する | 必須 | 型ごとに作られる ViewModel のテスト | 01 FR-INS-03 | FR-INS-03 |
| Add Component | Add Component（検索とカテゴリ付き。追加済みは灰色） | 必須 | 追加を Undo できる。「検索、カテゴリ、追加済みが灰色」の判定は 01 に無く未確定（[未確定事項](../../未確定事項/エディタ/25_Inspector.md) X-25-02） | 01 FR-INS-04、未確認事項 U-02 | FR-INS-04 |
| 基本コンポーネントの Inspector 表示 | Transform、Light、Camera、Mesh Renderer の表示 | 必須 | Transform / Light / Camera を編集して Undo できる。「S-03 と同じ見た目（L3）」は未確定（[未確定事項](../../未確定事項/エディタ/25_Inspector.md) N-18） | 01 FR-INS-05 | FR-INS-05 |
| Volume の Inspector | Volume の Inspector: Mode / Weight / Priority / Profile（New / Clone）、オーバーライドの一覧、ALL / NONE、行ごとの override チェック（外れた行は灰色で編集不可）、⋮ メニューの Reset / Remove、Add Override（検索とカテゴリ付き。追加済みは灰色）。Profile の変更はアセットに保存する | 必須 | 編集 → 保存 → 読み込みの往復で差分がない。「S-02 と同じ見た目（L3）」は未確定（[未確定事項](../../未確定事項/エディタ/25_Inspector.md) N-18） | 01 FR-INS-06、03 D-VOL-09、D-VOL-10 | FR-INS-06 |
| アセット参照フィールドの割り当て | アセット参照のフィールドは、ドラッグ＆ドロップと選択リストのどちらでも割り当てられる | 必須 | ViewModel テスト | 01 FR-INS-07 | FR-INS-07 |
| Material（Lit）の Inspector | Material（Lit）の Inspector。Project でマテリアルを選んだときにも出す | 必須 | 「S-09 と同じ見た目（L3）」は未確定（[未確定事項](../../未確定事項/エディタ/25_Inspector.md) N-18） | 01 FR-INS-08 | FR-INS-08 |
| Render Pipeline Asset の Inspector | Render Pipeline Asset の Inspector | 必須 | 「S-10 と同じ見た目（L3）」は未確定（[未確定事項](../../未確定事項/エディタ/25_Inspector.md) N-18） | 01 FR-INS-09 | FR-INS-09 |
| Color Curves 用カーブエディタ | カーブエディタ（Color Curves 用） | 必須 | カーブの編集と保存の往復 | 01 FR-INS-10、03 D-PP-05（カーブエディタは自作） | FR-INS-10 |

優先度は、01 に FR 単位の優先度が無いため、D-SCOPE-14 と U-09 に従い、すべて「必須」とした（任意・ストレッチ項目は完成の定義から外れるが、FR-INS には該当しない）。

前後の関係:

- 「Add Component」（FR-INS-04）は Volume に依存しない。Volume のコアと Inspector のあとに作る要件（未確認事項 U-02）には入らない。
- 「Volume の Inspector」（FR-INS-06）は、Volume のコア（FR-VOL-01）のあとに作る。
- 「Material（Lit）の Inspector」（FR-INS-08）と「Render Pipeline Asset の Inspector」（FR-INS-09）を、「空、時刻、SH9」より前に作るか後に作るかは決めていない（[01 の未確定事項](../../未確定事項/基盤/01_概要と範囲.md) P-01-01）。
- 「Color Curves 用カーブエディタ」（FR-INS-10）は、カラーグレーディング（FR-PP-04）と一緒に作る。

## 3. 決定事項

### 3.1 03_decisions.md の決定

| ID | 決定（原文） | 出典 |
|---|---|---|
| D-VOL-07（Inspector 側） | Profile は JSON のアセット。共有アセットなので、変更は同じ Profile を使う別シーンにも反映される | 03 §8、11-18 |
| D-VOL-09 | Volume の Inspector は 02_wireframes.md の S-02 の通り。⋮ メニューは、当面は Reset と Remove だけで、Copy / Paste Settings は作らない（D-SCOPE-13） | 03 §8、11-19。理由: 機能の振り分け（D-EDT-11）に合わせる |
| D-VOL-10 | Add Override のカテゴリは Post-processing / Lighting / Sky / Exposure。追加済みの型は灰色にする | 03 §8、11-18 |
| D-CNV-04 | 光の単位は物理単位（Directional = lux、Point / Spot = lm / cd）＋ 露出（EV100）＋ プリエクスポージャ（Light の Intensity の表示に関わる） | 03 §5、11-18 |
| D-CNV-05 | 粗さは Unity と同じく Smoothness（= 1 − Roughness）で持つ（Material の Inspector に関わる） | 03 §5、11-18 |
| D-CNV-06 | コンポーネント名、オーバーライド名、パラメータ名は Unity と同じにする | 03 §5、11-18 |
| D-RND-03（Inspector 側） | Lit マテリアル（Metallic ワークフロー: Base Color / Metallic / Smoothness / Normal / Occlusion / Emission）。Material の Inspector の入力はこれに従う（拡散・鏡面などの描画の内容は [12_描画.md](../描画/12_描画.md)） | 03 §6、11-18 |
| D-PP-05（カーブエディタ） | Color Curves のカーブエディタは自作（カラーグレーディングと一緒に作る） | 03 §9、11-18 |
| D-SCOPE-11 | 複数選択での同時編集、Inspector のロック、サムネイル、自動保存、レイアウトの切替、Preferences、矩形選択は作らない | 03 §2、11-19 |
| D-SCOPE-13（Inspector 側） | コンポーネントのコピー / ペースト（Volume の Copy / Paste Settings を含む）、Show Additional Properties、インポート設定の編集、Project Settings は作らない。代わりに、Tag と Layer の一覧は固定の既定値にし、インポートの設定は `.meta` を直接書き換える（代わりの手段は提案） | 03 §2、11-19。「代わりの手段」は原文で提案とされている。確定は「作らない」の部分と、Tag / Layer の固定（Q-PLC-04 でも決定済み） |
| D-EDT-03 | シーン・Undo・保存のデータはエディタ側（C#）が持つ。ランタイム（C++）は、エディタから受け取った内容で ECS のワールドを作って描く。Inspector は型情報から組み立てる | 03 §12、11-19（同日に変更） |
| D-EDT-10 | Undo はエディタ側（C#）のコマンドで行う。スライダーやギズモのドラッグは 1 回の Undo にまとめる | 03 §12、11-18（11-19 更新） |
| D-EDT-09 | パネル、CustomEditor、PropertyDrawer は C# の属性で自己登録する | 03 §12、11-19 |

### 3.2 04 の決定済み項目（06 §3 の記載。利用者が推奨案の採用を指示した）

| ID | 決定 | 出典 |
|---|---|---|
| Q-EDT-11 | 型情報（スキーマ）の受け渡し。ビルド時にファイルへ書き出し、エディタが読む（ランタイムが止まっていても編集を続けられる）。つないだときにハッシュを比べる（Q-EDT-16）。将来 C# でコンポーネントを書くときも同じ形を使う（D-SCOPE-07） | 04_open_issues.md、06 §3.2 |
| Q-EDT-12（Inspector 側） | Undo のまとめ方。テキストは確定（Enter かフォーカスが外れたとき）で 1 回。複数選択での削除やギズモ操作は 1 回にまとめる | 04、06 §3.2 |
| Q-PLC-04 | Tag と Layer の扱い。Layer は Volume の LayerMask に使う。一覧は固定の既定値にする（Project Settings は作らない。D-SCOPE-13）。Inspector のヘッダと、Volume のコアで使う | 04、06 §3.2 |
| Q-PLC-05 | Static の意味。当面は保存と表示だけ。BLAS をまとめるなどの最適化で後から使う | 04、06 §3.2 |
| Q-EDT-16 | つないだ直後にメッセージの版と型情報のハッシュを比べる。合わなければつながない（ビルドし直すよう表示する） | 06 §3.1 |

### 3.3 未確認事項.md で利用者が決めたこと（2026-11-20）

| ID | 決定 | 出典 |
|---|---|---|
| U-02 | FR-HIE-03、SV-02、PRJ-03〜05、ECS-04 を、Volume のコアと Inspector のあとに作る。範囲は狭めない（D-PH-08、2026-11-20）。FR-INS-04 は Volume に依存しないので移さない（本文を読んで確認した） | 未確認事項 U-02、03 D-PH-08 |
| U-03（検証方法） | 目視はなるべくしない。数値の条件に替え、替えられないものだけ L3 に残す。UI 自動化を導入する（D-EDT-13、Q-TST-02、Q-TST-04 を見直す）。使う道具、対象にする操作の範囲、テストの置き場所と実行時間は未決 | 未確認事項 U-03-1、6 |
| U-11（型情報） | メッセージと型情報は C++ の 1 か所を正とし、C# 側はビルド時に生成する（U-14 の決定 1。D-ECS-05、Q-EDT-11 と同じ考え方）。型情報の細目（既定値、カテゴリ、参照の種類、条件付き表示、Rendering Debugger の動的なスキーマ）は未決 | 未確認事項 U-11、U-14 |
| U-12 | ランタイムが止まっている間は、データの編集と保存だけ許す。Hierarchy・Inspector での編集、Undo、保存はできる。ランタイムの協力が要る操作は無効にし、「ランタイムを起動してください」と表示する | 未確認事項 U-12（決定の行） |

## 4. 画面

02_wireframes.md の画面 ID: S-02（Volume の Inspector と Add Override）、S-03（Directional Light と Add Component）、S-09（Material（Lit））、S-10（Render Pipeline Asset）。S-11（MToon）は [16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md)、S-16（Time Of Day と Animator）は [17_アニメーションと時刻.md](../キャラクター/17_アニメーションと時刻.md) に置く。

### S-02 Inspector: Global Volume と Add Override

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
| Lighting | Screen Space Ambient Occlusion、Screen Space Reflection、Surface Cache Global Illumination |
| Sky | Physically Based Sky |
| Exposure | Exposure |

- それぞれのオーバーライドは、その機能を作るときに一覧に足す。図は、Surface Cache GI まで作ったあとの例。Volume の Inspector（FR-INS-06）を作った時点で選べるのは、テスト用のダミーオーバーライド 2 種だけ（FR-VOL-03）。

### S-03 Inspector: Directional Light と Add Component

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
|   Skinned Mesh Renderer                  |
|   Volume                                 |
|   Reflection Probe                       |
+------------------------------------------+
```

- ヘッダ: Active、名前、Static、Tag、Layer（FR-INS-01）。Static と Tag / Layer の使い道は Q-PLC-04、Q-PLC-05。
- Transform の XYZ は軸ラベル付きの数値欄。
- Light の Intensity は物理単位（Directional は lux、Point / Spot は lm / cd。D-CNV-04）。Type によって単位と項目（Range、Spot Angle など）が変わる。
- Add Component は検索とカテゴリ付き。追加済みのものは (added) と灰色。Skinned Mesh Renderer は「セルルック、スキニング、アニメーション」を作るときに、Reflection Probe は「大気散乱の空と環境光」（FR-RND-05）を作るときに、一覧に足す。

### S-09 Inspector: Material（Lit）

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

### S-10 Inspector: Render Pipeline Asset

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
|   Upscaler Priority     (--)                                 |
| v Shadows                                                    |
|   Max Distance          [150      ]  m                       |
|   Cascade Count         [4        ]                          |
|   Resolution            [2048                  v]            |
| v Post-processing                                            |
|   Grading Mode          [High Dynamic Range    v]            |
|   LUT Size              [32       ]                          |
| v Renderer Features                                          |
|   [x] Toon (MToon)                                           |
|   [x] Surface Cache GI                                       |
|   [ Add Renderer Feature ]                                   |
+--------------------------------------------------------------+
```

- URP Asset に相当するアセット。Renderer Features の一覧に、トゥーンと SCGI の RenderFeature が並ぶ（D-RG-05）。それぞれ、「セルルック、スキニング、アニメーション」と「Surface Cache GI」を作るときに足す。
- 値は例。Upscaler Priority（図の `(--)`）は、「アップスケーラの選択」（FR-RND-08）を作るときに足す（D-RND-08）。

## 5. 他の仕様書への依存

- [01_概要と範囲.md](../基盤/01_概要と範囲.md): 範囲、完成の定義
- [02_規約.md](../基盤/02_規約.md): 光の単位（D-CNV-04）、Smoothness（D-CNV-05）、名前の規則（D-CNV-06）
- [12_描画.md](../描画/12_描画.md): Lit マテリアル、Render Pipeline Asset の中身（FR-INS-08、09 の対象）
- [13_Volume.md](../描画/13_Volume.md): Volume のコア、ブレンド、Profile の JSON（FR-VOL-01〜03）。FR-INS-06 の対象
- [14_ポストプロセス.md](../描画/14_ポストプロセス.md): Add Override に並ぶ 18 種、カーブ（FR-INS-10）
- [16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md): MToon の Inspector（FR-TOON-07）
- [17_アニメーションと時刻.md](../キャラクター/17_アニメーションと時刻.md): Time Of Day、Animator の Inspector
- [20_ECS.md](../基盤/20_ECS.md): コンポーネントの型情報（FR-ECS-05。Reflection）、エンティティ ID
- [21_通信と同期.md](21_通信と同期.md): 編集の送信、型情報のハッシュ比較（FR-EDT-16）、ランタイム停止時の動作
- [22_エディタ共通.md](22_エディタ共通.md): 型情報の書き出しと読み込み（FR-EDT-02）、Undo（FR-EDT-08）、属性による登録（FR-EDT-11）
- [24_Hierarchy.md](24_Hierarchy.md): 選択の共有
- [26_Project.md](26_Project.md): アセット参照のフィールドの割り当て先、Profile の保存先（GUID）
- [30_LightingとGameView.md](30_LightingとGameView.md): Lighting ウィンドウの Edit in Inspector
- [40_検証.md](../品質/40_検証.md): ViewModel テスト、UI 自動化（U-03-6）

## 6. 未確定事項

[未確定事項/25_Inspector.md](../../未確定事項/エディタ/25_Inspector.md)
