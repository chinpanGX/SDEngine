# 24 Hierarchy

| 項目 | 内容 |
|---|---|
| 対象 | エディタ（Editor.exe、WPF）の Hierarchy パネル（FR-HIE-01〜06） |
| 状態 | 確定（2026-11-21 に、未確定事項をすべて決めた） |
| 版 | v0.2（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映）（2026-11-22: ツリー表示（FR-HIE-01）に名前の部分一致だけの最小の検索を持たせ、検索（FR-HIE-06）はそれを広げる形にした。D-PH-20）（2026-12-05: ツリーの見た目（字下げと補助線、展開の矢印、種類ごとのアイコン、選択とホバーの色）を足した。D-EDT-44）（2026-12-05: Prefab の作成と配置のドラッグ、インスタンスの表示、Unpack を [32_Prefab](32_Prefab.md) に書いた。D-EDT-45） |
| 作成日 | 2026-11-20 |
| 出典 | docs/1次情報/草案/01_requirements.md §11（FR-HIE）、03_decisions.md（D-SCOPE-10〜13、D-TOON-05、D-EDT-03、D-EDT-08、D-EDT-10）、06_confirmed_requirements.md §3.2（Q-EDT-12、Q-PLC-06）、未確認事項.md（U-02、U-03、U-04、U-12）、02_wireframes.md（S-01、S-04、S-11）、[決定記録.md](../../1次情報/決定記録.md)（D-PH-20、D-ENG-59）。2026-11-21 に、利用者が未確定事項の推奨（notes B、C の案を含む）を採用した（D-PH-10）。採用した中身は 3.4 節 |

## 1. 目的と範囲

目的: シーンのエンティティをツリーで一覧し、選択、親子関係の変更、作成、リネーム、複製、削除、検索を行う（Unity の Hierarchy と同じ操作感。00_overview.md §1 の方針、02_wireframes.md S-01）。

作る:

- シーンのツリー表示（シーン名と未保存マーク）、複数選択、仮想化、名前の部分一致だけの最小の検索（FR-HIE-01。D-PH-20）
- ドラッグ＆ドロップによる親子関係と並び順の変更（FR-HIE-02）
- 作成メニュー（FR-HIE-03）、リネーム・複製・削除（FR-HIE-04）
- 非アクティブのエンティティの灰色表示（FR-HIE-05）
- 名前と種類による検索（FR-HIE-06。FR-HIE-01 の最小の検索を広げる）

作らない（出典: D-SCOPE-10、D-SCOPE-11、D-SCOPE-13、01_requirements.md §20）:

- 複数シーンの同時編集（D-SCOPE-10）（Prefab は作る。D-SCOPE-15。[32_Prefab](32_Prefab.md)）
- 複数選択での同時編集、矩形選択、サムネイル、自動保存、レイアウトの切替（D-SCOPE-11。複数選択は Ctrl / Shift を押しながらのクリックと Hierarchy で行う）
- 表示・選択ロックの切替、ボーンの表示とクリック選択（D-SCOPE-13。ボーンは Hierarchy から選ぶ）

## 2. 要件

「Hierarchy の作成メニュー」（FR-HIE-03）は、Volume のコアと Inspector のあとに作る（未確認事項.md の U-02、D-PH-08。2026-11-20 に、範囲を狭めず、要件を丸ごと移すと決めた）。「作成物の注視点への配置」（FR-PLC-01）は FR-HIE-03 に依存する。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Hierarchy のツリー表示と複数選択 | シーンのツリー表示（シーン名と未保存マーク）、Ctrl / Shift の複数選択。大きな階層でも重くならない（仮想化）。目安の規模は、Sponza と VRM のボーンを合わせた数百行で、操作が重くならないこと（Q-PLC-06）。名前の部分一致だけの最小の検索を持つ（検索ボックスに入れた文字を名前に含むエンティティだけを出す。種類での絞り込みと、検索を消したときに選択位置まで開くことは「Hierarchy の検索」（FR-HIE-06）で足す。D-PH-20）。ツリーの見た目は、階層ごとの字下げと縦の補助線、子を持つ項目の展開の矢印、種類ごとのアイコン、選択とマウスを乗せた行のはっきりした色を持つ（D-EDT-44）。アイコンはエンティティの主なコンポーネント（Camera、Light、Mesh Renderer など）で選ぶ | 必須 | ViewModel テスト: Sponza と VRM のボーンを合わせた階層（数百行。Q-PLC-06）で、ツリーの構築が 500 ms 以下、選択・展開・検索（この要件の最小の検索）がそれぞれ 100 ms 以下。UI 自動化（FlaUI）: 同じ階層を表示したとき、画面の上に実際に作られた項目の数が 100 以下（仮想化の確認）。10,000 ノードは基準にしない。UI 自動化: 子を持つ項目に展開の矢印があり、各項目に種類のアイコンが出る（D-EDT-44） | 01 FR-HIE-01、06 §3.2 Q-PLC-06、未確定事項 N-10 の推奨（2026-11-21、利用者の決定）、D-PH-20、D-EDT-44 | FR-HIE-01 |
| Hierarchy のドラッグ＆ドロップ | ドラッグ＆ドロップで親子関係と並び順を変える | 必須 | Undo できる（コマンドの C# テスト） | 01 FR-HIE-02 | FR-HIE-02 |
| Hierarchy の作成メニュー | 作成メニュー（右クリックと GameObject メニュー）: Create Empty、3D Object（Cube / Sphere / Plane）、Light（Directional / Point / Spot）、Camera、Volume（Global / Box / Sphere） | 必須 | 作成を Undo できる | 01 FR-HIE-03、未確認事項 U-02 | FR-HIE-03 |
| リネーム・複製・削除 | リネーム（F2・ダブルクリック）、複製（Ctrl+D）、削除（Delete） | 必須 | Undo できる | 01 FR-HIE-04 | FR-HIE-04 |
| 非アクティブの灰色表示 | 非アクティブのエンティティを灰色で表示する | 必須 | ViewModel テスト | 01 FR-HIE-05 | FR-HIE-05 |
| Hierarchy の検索 | 検索: 「Hierarchy のツリー表示と複数選択」（FR-HIE-01）の最小の検索（名前の部分一致）を広げる（D-PH-20、D-PH-17）。検索ボックスに入れた文字を名前に含むエンティティだけを一覧に出す。`t:Light` のように書くと、コンポーネントの種類で絞り込む。検索を消すと、選択したエンティティの位置までツリーを開く（D-SCOPE-12） | 必須 | 絞り込み結果の ViewModel テスト（名前、種類、両方）。ViewModel テスト: 検索を消したあと、選択エンティティの祖先がすべて展開されている | 01 FR-HIE-06、未確定事項 X-24-03 の推奨（2026-11-21、利用者の決定）、D-PH-20 | FR-HIE-06 |

優先度は、01 に FR 単位の優先度が無いため、D-SCOPE-14 の「完成の定義は §2〜§18、§21、§22 の全範囲」に従い、すべて「必須」とした（任意・ストレッチ項目は完成の定義から外れる。U-09。FR-HIE には該当する任意項目はない）。

## 3. 決定事項

### 3.1 03_decisions.md の決定

| ID | 決定（原文） | 出典 |
|---|---|---|
| D-SCOPE-10 | Prefab、複数シーンの同時編集、プラグイン、ショートカットの変更、UI の多言語化、地形、ペイントや散布による大量配置は作らない。ゲームロジック用のスクリプト（MonoBehaviour のようなもの）も作らない | 03 §2、日付 11-19（同日に変更） |
| D-SCOPE-11 | 複数選択での同時編集、Inspector のロック、サムネイル、自動保存、レイアウトの切替、Preferences、矩形選択は作らない（複数選択は Ctrl / Shift を押しながらのクリックと Hierarchy で行う） | 03 §2、11-19 |
| D-SCOPE-12（Hierarchy 側） | Hierarchy と Project の検索を作る。名前の一部と、種類（`t:Light` など）で絞り込む。（原文は、絞り込み方を提案としている。2026-11-21 に、FR-HIE-06 の本文（名前の一部、`t:Light` 形式、検索を消すと選択位置まで開く）を確定とした。3.4 節） | 03 §2、11-19 |
| D-SCOPE-13（Hierarchy 側） | 視点切替キューブ、頂点・面へのスナップ、コンポーネントのコピー / ペースト（Volume の Copy / Paste Settings を含む）、Show Additional Properties、表示・選択ロックの切替、インポート設定の編集、Project Settings、スタックトレースからソースを開く、ボーンの表示とクリック選択は作らない。代わりに、Tag と Layer の一覧は固定の既定値にし、インポートの設定は `.meta` を直接書き換え、ボーンは Hierarchy から選ぶ（代わりの手段は提案） | 03 §2、11-19。「代わりの手段」は原文で提案とされている。確定は「作らない」の部分 |
| D-TOON-05（Hierarchy 側） | スキニングを入れる。glTF の skin を読み、ボーンはエンティティとして Hierarchy に並べる。ポーズが変わったときだけコンピュートシェーダーで変形し、結果の頂点バッファを全パスで使う。ポーズはボーンの Transform としてシーンに保存する | 03 §11、11-19 |
| D-EDT-03 | シーン・Undo・保存のデータはエディタ側（C#）が持つ。ランタイム（C++）は、エディタから受け取った内容で ECS のワールドを作って描く。シーンのファイルを書くのはエディタだけで、ランタイムは同じファイルを読める（ヘッドレスの画像テスト用）。Inspector は型情報から組み立てる | 03 §12、11-19（同日に変更） |
| D-EDT-08 | 見た目は Unity 風のダークテーマ。既定レイアウトは Unity と同じ配置（S-01） | 03 §12、11-18 |
| D-EDT-10 | Undo はエディタ側（C#）のコマンドで行う（D-EDT-03）。スライダーやギズモのドラッグは 1 回の Undo にまとめる | 03 §12、11-18（11-19 更新） |

### 3.2 04 の決定済み項目（06 §3 の記載。利用者が推奨案の採用を指示した）

| ID | 決定 | 出典 |
|---|---|---|
| Q-PLC-06 | Hierarchy の行数の目安。Sponza と VRM のボーンを合わせた数百行で、操作が重くならないこと（仮想化を前提） | 04_open_issues.md、06 §3.2 |
| Q-EDT-12（Hierarchy 側） | Undo のまとめ方。テキストは確定（Enter かフォーカスが外れたとき）で 1 回。複数選択での削除やギズモ操作は 1 回にまとめる | 04_open_issues.md、06 §3.2 |

### 3.3 未確認事項.md で利用者が決めたこと（2026-11-20）

| ID | 決定 | 出典 |
|---|---|---|
| U-02 | FR 全体を、Volume のコアと Inspector のあとに作る（FR-HIE-03、SV-02、PRJ-03〜05、ECS-04）。FR-INS-04 は移さない。範囲は狭めない（D-PH-08、2026-11-20。FR-HIE-03 は Create Empty / Cube / Light / Camera の作成も含み、これらも一緒に移る） | 未確認事項 U-02、03 D-PH-08 |
| U-04 | エンティティ ID は、エディタが発番する GUID（128bit）。シーン JSON にも同じ ID で保存する。ランタイムは受け取った GUID を EnTT の entity に対応づける表を持つ。削除しても再利用しない（Undo で同じ ID を復元する）。アセットの GUID（FR-PRJ-05）とは、形式は同じ（128bit）で、別々の表で管理する（D-CNV-07、2026-11-20）。シーンのファイルは D-ENG-59 で Unity と同じ YAML になり、GUID は GameObject のドキュメントの `m_EntityGuid` に持つ | 未確認事項 U-04、03 §5、D-ENG-59 |
| U-12 | ランタイムが止まっている間は、データの編集と保存だけ許す。Hierarchy・Inspector での編集、Undo、保存はできる。モデルの配置や深度からのピッキングなど、ランタイムの協力が要る操作は無効にし、「ランタイムを起動してください」と表示する（FR-EDT-15 の「編集を失わない」を満たす）。Project から Hierarchy へのモデルのドロップも無効にする（3.4 節） | 未確認事項 U-12（決定の行） |
| U-03（検証方法） | 目視はなるべくしない。数値の条件に替え、替えられないものだけ L3 に残す。UI 自動化を導入する（Q-TST-04 の「しない」をやめる。D-EDT-13 と Q-TST-02 も見直す）。2026-11-21: 道具は FlaUI（MIT）。xUnit から本物の Editor.exe を起動して操作する。範囲は部品の有無、名前、並び、有効・無効、パネル内の操作（画素は比べない）。置き場は `Tests/Editor.UiTests/`（L2）。タスクの状態は 4 つ（未着手、実装済み・未検証、検証済み、承認済み） | 未確認事項 U-03-1、5、6。道具、範囲、置き場は未確定事項 P-40-01 の推奨（2026-11-21、利用者の決定） |

### 3.4 2026-11-21 に決めたこと（未確定事項の推奨。利用者の決定。D-PH-10）

| 項目 | 決定 | 出典 |
|---|---|---|
| 規模の基準 | Q-PLC-06（数百行）を正とする。FR-HIE-01 の判定は、Sponza と VRM のボーンを合わせたシーン（数百行）で行う。notes B の 10,000 ノードは基準にしない | 未確定事項 N-10 の推奨。2026-11-21、利用者の決定 |
| 検索の絞り込み方（D-SCOPE-12 の「提案」） | FR-HIE-06 の本文（名前の一部、`t:Light` 形式、検索を消すと選択位置まで開く）を確定とする。D-SCOPE-12 の「提案」の中身と 01 の本文は同じで、食い違っていない | 未確定事項 X-24-04 の推奨。2026-11-21、利用者の決定 |
| ランタイム停止中のドロップ | Project から Hierarchy へのモデルのドロップは、ランタイムが止まっている間は無効にし、「ランタイムを起動してください」と出す（モデルのノード構成はランタイムに問い合わせるため。Q-EDT-17）。テクスチャやマテリアルを Inspector のアセット欄へ落とす操作は、データの編集なので停止中も有効 | 未確定事項 24 の U-12 の項目の推奨。2026-11-21、利用者の決定 |
| UI 自動化に載せる操作 | Hierarchy で UI 自動化に載せるのは、仮想化の確認（FR-HIE-01）だけ。ドラッグ＆ドロップ（FR-HIE-02）とショートカットは、コマンドの C# テストと [22_エディタ共通.md](22_エディタ共通.md) の決定に従う | 未確定事項 24 の U-03-6 の項目の推奨。2026-11-21、利用者の決定 |

### 3.5 2026-11-22 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-PH-20 | (2) 「Hierarchy のツリー表示と複数選択」（FR-HIE-01）は、名前の部分一致だけの最小の検索を作り、検索の 100 ms もそこで確かめる。「Hierarchy の検索」（FR-HIE-06）はそれを広げる（D-PH-17）。(1) は [25_Inspector.md](25_Inspector.md) | 決定記録（11-22） |

## 4. 画面

02_wireframes.md の画面 ID と対応: S-01（メインウィンドウ。Hierarchy は左）、S-04（作成メニュー）、S-11（ボーンのポーズ付け。Hierarchy 側）。

02 の画面一覧の S-04 と S-01 は、U-02 の反映前のまま。作成メニュー（FR-HIE-03）は、U-02 により、Volume のコアと Inspector のあとに作る。

### S-01 メインウィンドウ（既定レイアウト）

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

- ツールバーの `[Layers v]` は置かない（Layer ごとの表示・選択ロックを作らないため。D-SCOPE-13。2026-11-21、利用者の決定。[22_エディタ共通.md](22_エディタ共通.md)）。図は 02 のまま。
- 配置は Unity の既定レイアウトと同じ（D-EDT-08）。左に Hierarchy、中央に Scene / Game、右に Inspector、下に Project / Console / Rendering Debugger のタブ、最下段にステータスバー。
- Hierarchy の `[+ v]` は作成メニュー（S-04）。その右が検索欄（FR-HIE-06）。名前の一部か、`t:Light` のような種類で絞り込む。
- 選択は Hierarchy・Scene View・Inspector で共有する（FR-EDT-10）。

（S-01 のうち、ツールバー、Scene View、ステータスバーの説明は [22_エディタ共通.md](22_エディタ共通.md) と [23_SceneView.md](23_SceneView.md) が扱う。上は Hierarchy に関わる箇所だけを残した。ワイヤーの図は 02 のまま）

### S-04 作成メニュー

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
- Hierarchy にドロップしても作れる（Project からのドラッグ＆ドロップ。[26_Project.md](26_Project.md)、[28_配置.md](28_配置.md)）。

### S-11 ボーンのポーズ付け（Hierarchy 側）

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

## 5. 他の仕様書への依存

- [01_概要と範囲.md](../基盤/01_概要と範囲.md): 範囲と完成の定義（D-SCOPE-14）
- [02_規約.md](../基盤/02_規約.md): 座標系など（Hierarchy 自体は直接使わない）
- [20_ECS.md](../基盤/20_ECS.md): エンティティ、親子関係（Parent と子のリスト。Q-ECS-02〜05）、エンティティ ID（U-04）
- [21_通信と同期.md](21_通信と同期.md): 編集のランタイムへの送信（FR-EDT-03）、同期、ランタイム停止時の動作
- [22_エディタ共通.md](22_エディタ共通.md): 選択の共有（FR-EDT-10）、Undo / Redo（FR-EDT-08）、ショートカット（FR-EDT-07）、シーンの保存（FR-EDT-09）
- [23_SceneView.md](23_SceneView.md): 選択の共有、クリック選択、ギズモ
- [25_Inspector.md](25_Inspector.md): 選択したエンティティの表示
- [26_Project.md](26_Project.md): Project から Hierarchy へのドロップ（FR-PRJ-02）
- [28_配置.md](28_配置.md): 作成したものの置き場所（FR-PLC-01）
- [13_Volume.md](../描画/13_Volume.md): Volume の作成（FR-HIE-03 が U-02 で Volume 後になった理由）
- [16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md): ボーンの表示とポーズ（FR-TOON-05、06）
- [40_検証.md](../品質/40_検証.md): ViewModel テスト、UI 自動化（U-03-6）

## 6. 未確定事項

未確定の項目は無い（2026-11-21 にすべて決め、未確定事項のファイルを消した）。
