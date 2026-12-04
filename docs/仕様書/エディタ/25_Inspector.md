# 25 Inspector

| 項目 | 内容 |
|---|---|
| 対象 | エディタ（Editor.exe、WPF）の Inspector パネル（FR-INS-01〜10）。Volume の Inspector、Add Component、コンポーネントのヘッダ、型情報からの自動表示 |
| 状態 | 確定（2026-11-21 に、未確定事項をすべて決めた） |
| 版 | v0.2（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映）（2026-11-22: コンポーネントの有効チェック（`enabled`）、表示名の規則、ヘルプの URL の引き方、Light の Intensity の単位の表を足した。D-EDT-17）（2026-11-22: Light の Shadow Type、Depth Bias、Normal Bias、Camera の絞り・シャッター速度・ISO と Anti-aliasing、S-03 の Camera と Mesh Renderer の項目と並び、Profile の New / Clone のファイルの置き場所、マニュアルのページが無い型の (?) を無効にすること、S-10 の HDR Output を足し、FR-INS-08 の受け入れ条件の S-09 をこの仕様書の S-09 にした。D-PH-15）（2026-11-22: アセット参照の型と Mesh Renderer の Materials の行の受け入れ条件を FR-INS-07 に移した。Profile、Material、Render Pipeline Asset のファイルを Unity と同じ YAML にした。UI テストの起動の `--select` を書いた。D-PH-20、D-ENG-59、D-ENG-60、D-EDT-19）（2026-11-23: Add Component と Add Override の一覧の出どころ（`schema.json` の `components` と `volumeOverrides`）を分けた。D-VOL-14。型情報からの自動表示の型に、アセット参照の並び（Unity の配列の見せ方）を足し、FR-INS-07 で作って確かめることにした。D-EDT-27。FR-INS-02 の行に、表に無い型の (?) を無効にすることを書いた（3.6 節の (5) と同じ））（2026-11-28: Camera に Background Type と Background Color を足した。D-EDT-39）（2026-11-30: Renderer Feature ごとの有効の印を足した。D-EDT-41）（2026-12-05: Prefab のインスタンスの表示と上書きを [32_Prefab](32_Prefab.md) に書いた。D-EDT-45） |
| 作成日 | 2026-11-20 |
| 出典 | docs/1次情報/草案/01_requirements.md §12（FR-INS）、03_decisions.md（D-VOL-07、D-VOL-09、D-VOL-10、D-CNV-04、D-RND-03、D-SCOPE-11、D-SCOPE-13、D-EDT-03、D-EDT-10）、04_open_issues.md と 06_confirmed_requirements.md §3.2（Q-EDT-11、Q-EDT-12、Q-PLC-04、Q-PLC-05）、未確認事項.md（U-02、U-03、U-11、U-12）、02_wireframes.md（S-02、S-03、S-09、S-10）、[決定記録.md](../../1次情報/決定記録.md)（D-EDT-17、D-PH-15、D-PH-20、D-ENG-59、D-ENG-60、D-EDT-19）、仮の ID の決定（D-VOL-14、D-EDT-27。3.7 節）、作業の計画の決めたこと（[FR-INS-05](../../実装計画/03_エディタの土台とVolume/FR-INS-05.md)、[FR-INS-06](../../実装計画/03_エディタの土台とVolume/FR-INS-06.md)、[FR-INS-08](../../実装計画/06_PBRライティングと影/FR-INS-08.md)、[FR-RND-02](../../実装計画/06_PBRライティングと影/FR-RND-02.md)、[FR-RND-04](../../実装計画/06_PBRライティングと影/FR-RND-04.md)、[FR-RND-06](../../実装計画/10_TAAと画面空間エフェクト/FR-RND-06.md)、[FR-PP-07](../../実装計画/09_ポストプロセス/FR-PP-07.md)）。2026-11-21 に、利用者が未確定事項の推奨（notes B、C の案を含む）を採用した（D-PH-10）。採用した中身は 3.4 節。決定記録（D-EDT-39。3.8 節） |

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
| Inspector のヘッダ | ヘッダ: Active、名前、Static、Tag、Layer。Tag と Layer の既定値は 3.4 節。2 つ以上選んでいるときは「N 個のオブジェクトを選択中。複数の同時編集には対応しない」と出し、編集欄は出さない | 必須 | ViewModel テスト（1 つ選んだときと、2 つ以上選んだときの表示を含む） | 01 FR-INS-01、未確定事項 X-25-05、X-25-06 の推奨（2026-11-21、利用者の決定） | FR-INS-01 |
| コンポーネントの折りたたみヘッダと行 | コンポーネントごとの折りたたみヘッダ（有効チェック、ヘルプ、⋮ メニューの Reset / Remove）と、2 列のプロパティ行。ヘルプ（?）は、Unity のマニュアルの同名のページを既定のブラウザで開く。有効チェックは、コンポーネントの `enabled` という名前の bool のフィールドで表し、ヘッダのチェックとして出す。表示名は Unity の NicifyVariableName と同じ規則で作る。ヘルプの URL はエディタの表で引く（型情報には足さない）（D-EDT-17）。表に無い型（マニュアルのページが無い型）の (?) は無効にする（3.6 節の (5)） | 必須 | ViewModel テスト | 01 FR-INS-02、未確定事項 X-25-09 の推奨（2026-11-21、利用者の決定）、D-EDT-17 | FR-INS-02 |
| 型情報からの自動表示 | 型情報からの自動表示: int / float / bool / enum / Vector2〜4 / Color（HDR）/ 文字列 / アセット参照 / アセット参照の並び（Unity の配列の見せ方: 要素の数、要素ごとのアセット参照の欄、「+」と「−」。並べ替えは作らない。D-EDT-27）。Range / Min / Header / Tooltip / HideInInspector に対応する。型情報のメタ情報は `min`、`max`、`range`、`tooltip`、`header`、`hideInInspector`、`hdr`、`showAlpha`、`unit`、`step`。既定値、カテゴリ、参照、条件付き表示は 3.4 節 | 必須 | 型ごとに作られる ViewModel のテスト。C++ の構造体の既定値と、型情報の既定値が一致するテスト。アセット参照の型は、GUID と `.meta`（FR-PRJ-05）が無いと作れないので、ここでは確かめず、「アセット参照フィールドの割り当て」（FR-INS-07）の受け入れ条件で確かめる（D-PH-20）。アセット参照の並びも同じく FR-INS-07 で確かめる（D-EDT-27） | 01 FR-INS-03、未確認事項 U-11 の項目の推奨（2026-11-21、利用者の決定）、D-PH-20 | FR-INS-03 |
| Add Component | Add Component（検索とカテゴリ付き。追加済みは灰色）。一覧は型情報の `components` だけから作り、Volume のオーバーライド（`volumeOverrides`）は出さない（D-VOL-14） | 必須 | 追加を Undo できる。ViewModel テスト: 検索文字による絞り込み、カテゴリごとの分類、追加済みのコンポーネントの無効フラグ | 01 FR-INS-04、未確認事項 U-02、未確定事項 X-25-02 の推奨（2026-11-21、利用者の決定） | FR-INS-04 |
| 基本コンポーネントの Inspector 表示 | Transform、Light、Camera、Mesh Renderer の表示。Light の Intensity の単位は、Type ごとの単位の表をエディタに持って切り替える（D-EDT-17）。表示する項目と並びは S-03 の図と注（Light の Shadow Type、Depth Bias、Normal Bias、Camera の Background Type、Background Color、Projection、Field Of View、Clipping Planes の Near / Far、Volume Mask、Anti-aliasing、絞り・シャッター速度・ISO、Mesh Renderer の Materials） | 必須 | Transform / Light / Camera を編集して Undo できる。UI 自動化（FlaUI）: Transform、Light、Camera、Mesh Renderer の項目が、S-03 の並びと名前で存在する（画素は判定しない。期待値は、この仕様書の S-03 の図と注から作る）。Mesh Renderer の Materials の行は、GUID と `.meta`（FR-PRJ-05）が無いと作れないので、ここでは確かめず、「アセット参照フィールドの割り当て」（FR-INS-07）の受け入れ条件で確かめる（D-PH-20） | 01 FR-INS-05、未確定事項 N-18 の推奨（2026-11-21、利用者の決定）、D-EDT-17、作業の計画の決めたこと（FR-INS-05、FR-RND-02、FR-RND-04、FR-RND-06。D-PH-15）、D-PH-20、D-EDT-39 | FR-INS-05 |
| Volume の Inspector | Volume の Inspector: Mode / Weight / Priority / Profile（New / Clone）、オーバーライドの一覧、ALL / NONE、行ごとの override チェック（外れた行は灰色で編集不可）、⋮ メニューの Reset / Remove、Add Override（検索とカテゴリ付き。追加済みは灰色。一覧は型情報の `volumeOverrides` だけから作る。D-VOL-14）。Profile の変更はアセットに保存する（保存の操作で書く。3.4 節）。Profile の New / Clone は、`Assets/Scenes/<シーン名>/`（シーンが未保存のときは `Assets/`）にファイルを作る（3.6 節）。マニュアルのページが無い型の (?) は無効にする | 必須 | 編集 → 保存 → 読み込みの往復で差分がない。ViewModel テスト: Add Override の検索文字による絞り込み、カテゴリごとの分類、追加済みのオーバーライドの無効フラグ。UI 自動化（FlaUI）: S-02 の要素（Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェック）が存在し、チェックが外れた行は IsEnabled が false（画素は判定しない） | 01 FR-INS-06、03 D-VOL-09、D-VOL-10、未確定事項 N-18、X-25-02、X-25-07 の推奨（2026-11-21、利用者の決定）、作業の計画の決めたこと（FR-INS-06。D-PH-15） | FR-INS-06 |
| アセット参照フィールドの割り当て | アセット参照のフィールドは、ドラッグ＆ドロップと選択リストのどちらでも割り当てられる。アセット参照の並び（Mesh Renderer の Materials など）は、Unity の配列の見せ方（要素の数、要素ごとのアセット参照の欄、「+」と「−」。並べ替えは作らない）で出し、要素ごとに同じ欄で割り当てる（D-EDT-27）。Volume の Texture パラメータは型情報の `ftype: ref`、`assetType: Texture` に従い、GUID で指すアセット参照欄にする。ファイルの表記は [13_Volume.md](../描画/13_Volume.md) §3.1 | 必須 | ViewModel テスト（並びの要素の数、「+」、「−」と、要素の割り当てを含む）。加えて、「型情報からの自動表示」（FR-INS-03）と「基本コンポーネントの Inspector 表示」（FR-INS-05）から移した 2 つ（D-PH-20）: (1) アセット参照の型の ViewModel が型情報から作られる（FR-INS-03 の「型ごとに作られる ViewModel のテスト」のアセット参照の分）。(2) UI 自動化（FlaUI）: Mesh Renderer の Materials の行が、S-03 の並びと名前で存在する（画素は判定しない） | 01 FR-INS-07、D-PH-20、D-EDT-27、D-PH-31 による自己解決（`4462be1`） | FR-INS-07 |
| Material（Lit）の Inspector | Material（Lit）の Inspector。Project でマテリアルを選んだときにも出す。Material のファイルは `.mat`（Unity と同じ YAML。D-ENG-60。中身は [26_Project.md](26_Project.md) §3.5） | 必須 | UI 自動化（FlaUI）: S-09 の要素が、この仕様書の S-09 の並びと名前で存在する（画素は判定しない） | 01 FR-INS-08、未確定事項 N-18 の推奨（2026-11-21、利用者の決定）、作業の計画の決めたこと（FR-INS-08。D-PH-15） | FR-INS-08 |
| Render Pipeline Asset の Inspector | Render Pipeline Asset の Inspector。ファイルは `.renderpipeline`（Unity と同じ YAML。項目はこの仕様書の S-10 の並び。D-ENG-60）。Default Volume Profile の欄（Volume の Default Profile の置き場所。[13_Volume.md](../描画/13_Volume.md) §3.2）と、「Toon: Receive SSAO」「Toon: Receive SSR」の 2 つの bool（既定は両方 false。[16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md) §2 の注）を持つ。HDR Output（Off / HDR10 / scRGB）を持ち、Game View と、エディタ無しで動かすときのウィンドウに掛ける（Scene View は SDR のまま。FR-PP-07） | 必須 | UI 自動化（FlaUI）: S-10 の要素が、この仕様書の S-10 の図（02 の S-10 に、Default Volume Profile と Toon: Receive SSAO / SSR と HDR Output を足したもの）の並びと名前で存在する（画素は判定しない） | 01 FR-INS-09、未確定事項 N-18、X-13-03、N-16-04 の推奨（2026-11-21、利用者の決定）、作業の計画の決めたこと（FR-PP-07。D-PH-15） | FR-INS-09 |
| Color Curves 用カーブエディタ | カーブエディタ（Color Curves 用） | 必須 | カーブの編集と保存の往復 | 01 FR-INS-10、03 D-PP-05（カーブエディタは自作） | FR-INS-10 |

優先度は、01 に FR 単位の優先度が無いため、D-SCOPE-14 と U-09 に従い、すべて「必須」とした（任意・ストレッチ項目は完成の定義から外れるが、FR-INS には該当しない）。

前後の関係:

- 「Add Component」（FR-INS-04）は Volume に依存しない。Volume のコアと Inspector のあとに作る要件（未確認事項 U-02）には入らない。
- 「Volume の Inspector」（FR-INS-06）は、Volume のコア（FR-VOL-01）に依存する。
- 「Color Curves 用カーブエディタ」（FR-INS-10）は、カラーグレーディング（FR-PP-04）の Color Curves で使う。

Camera の Dithering は bool で既定は off。ポストプロセスの画像テストでは on にする（FR-PP-01）。Color Curves の編集範囲は time、value ともに 0〜1 の正方形とし、キーは範囲内で動かす（FR-INS-10）。（D-DOC-101）

Light の Range は既定 10 m、Spot Angle は 30°、Inner Spot Angle は 21.80208°。Depth Bias と Normal Bias はいずれも既定 1、範囲 0〜10。物理カメラの既定値は f/16、1/200 秒、ISO 200（FR-RND-02〜04）。（D-DOC-102）

任意機能 FR-RND-09 の Directional の影フィルタ（既定 PCF 5×5、選択肢 PCSS）と拡散の式（既定 Lambert、選択肢 Burley）は Render Pipeline Asset で選ぶ。FR-RND-10 の Camera の表示順は None、FXAA、TAA とし、保存する FXAA の値は 2 とする。（D-DOC-103）

## 3. 決定事項

### 3.1 03_decisions.md の決定

| ID | 決定（原文） | 出典 |
|---|---|---|
| D-VOL-07（Inspector 側） | Profile は JSON のアセット。共有アセットなので、変更は同じ Profile を使う別シーンにも反映される（保存の操作でファイルに書いたあとに、そのファイルが共有される、と読む。3.4 節）。「JSON のアセット」は D-ENG-59 で置き換えた（Unity と同じ YAML。3.5 節） | 03 §8、11-18 |
| D-VOL-09 | Volume の Inspector は 02_wireframes.md の S-02 の通り。⋮ メニューは Reset と Remove だけで、Copy / Paste Settings は作らない（D-SCOPE-13。期限なし） | 03 §8、11-19。理由: 機能の振り分け（D-EDT-11）に合わせる。原文の「Phase 1 では」は、フェーズをなくした（D-PH-08）ので時期を限る意味に読まない（2026-11-21、未確定事項 X-25-08 を消した） |
| D-VOL-10 | Add Override のカテゴリは Post-processing / Lighting / Sky / Exposure。追加済みの型は灰色にする | 03 §8、11-18 |
| D-VOL-11 | GUID と .meta（FR-PRJ-05）ができるまで、Volume は Profile をファイルのパスで指す。FR-PRJ-05 ができたら GUID で指すように替え、パスで保存したシーンは読み込むときに GUID に直す | 03 D-VOL-11（11-21） |
| D-CNV-04 | 光の単位は物理単位（Directional = lux、Point / Spot = lm / cd）＋ 露出（EV100）＋ プリエクスポージャ（Light の Intensity の表示に関わる） | 03 §5、11-18 |
| D-CNV-05 | 粗さは Unity と同じく Smoothness（= 1 − Roughness）で持つ（Material の Inspector に関わる） | 03 §5、11-18 |
| D-CNV-06 | コンポーネント名、オーバーライド名、パラメータ名は Unity と同じにする | 03 §5、11-18 |
| D-RND-03（Inspector 側） | Lit マテリアル（Metallic ワークフロー: Base Color / Metallic / Smoothness / Normal / Occlusion / Emission）。Material の Inspector の入力はこれに従う（拡散・鏡面などの描画の内容は [12_描画.md](../描画/12_描画.md)） | 03 §6、11-18 |
| D-PP-05（カーブエディタ） | Color Curves のカーブエディタは自作（カラーグレーディングと一緒に作る） | 03 §9、11-18 |
| D-SCOPE-11 | 複数選択での同時編集、Inspector のロック、サムネイル、自動保存、レイアウトの切替、Preferences、矩形選択は作らない | 03 §2、11-19 |
| D-SCOPE-13（Inspector 側） | コンポーネントのコピー / ペースト（Volume の Copy / Paste Settings を含む）、Show Additional Properties、インポート設定の編集、Project Settings は作らない。代わりに、Tag と Layer の一覧は固定の既定値にし、インポートの設定は `.meta` を直接書き換える（代わりの手段は提案） | 03 §2、11-19。「代わりの手段」は原文で提案とされている。確定は「作らない」の部分と、Tag / Layer の固定（Q-PLC-04 でも決定済み）。固定の既定値の中身は 3.4 節 |
| D-EDT-03 | シーン・Undo・保存のデータはエディタ側（C#）が持つ。ランタイム（C++）は、エディタから受け取った内容で ECS のワールドを作って描く。Inspector は型情報から組み立てる | 03 §12、11-19（同日に変更） |
| D-EDT-10 | Undo はエディタ側（C#）のコマンドで行う。スライダーやギズモのドラッグは 1 回の Undo にまとめる | 03 §12、11-18（11-19 更新） |
| D-EDT-09 | パネル、CustomEditor、PropertyDrawer は C# の属性で自己登録する | 03 §12、11-19 |

### 3.2 04 の決定済み項目（06 §3 の記載。利用者が推奨案の採用を指示した）

| ID | 決定 | 出典 |
|---|---|---|
| Q-EDT-11 | 型情報（スキーマ）の受け渡し。ビルド時にファイルへ書き出し、エディタが読む（ランタイムが止まっていても編集を続けられる）。つないだときにハッシュを比べる（Q-EDT-16）。将来 C# でコンポーネントを書くときも同じ形を使う（D-SCOPE-07） | 04_open_issues.md、06 §3.2 |
| Q-EDT-12（Inspector 側） | Undo のまとめ方。テキストは確定（Enter かフォーカスが外れたとき）で 1 回。複数選択での削除やギズモ操作は 1 回にまとめる | 04、06 §3.2 |
| Q-PLC-04 | Tag と Layer の扱い。Layer は Volume の LayerMask に使う。一覧は固定の既定値にする（Project Settings は作らない。D-SCOPE-13）。Inspector のヘッダと、Volume のコアで使う。既定値の中身と LayerMask の選び方は 3.4 節 | 04、06 §3.2 |
| Q-PLC-05 | Static の意味。当面は保存と表示だけ。BLAS をまとめるなどの最適化で後から使う | 04、06 §3.2 |
| Q-EDT-16 | つないだ直後にメッセージの版と型情報のハッシュを比べる。合わなければつながない（ビルドし直すよう表示する） | 06 §3.1 |

### 3.3 未確認事項.md で利用者が決めたこと（2026-11-20）

| ID | 決定 | 出典 |
|---|---|---|
| U-02 | FR-HIE-03、SV-02、PRJ-03〜05、ECS-04 を、Volume のコアと Inspector のあとに作る。範囲は狭めない（D-PH-08、2026-11-20）。FR-INS-04 は Volume に依存しないので移さない（本文を読んで確認した） | 未確認事項 U-02、03 D-PH-08 |
| U-03（検証方法） | 目視はなるべくしない。数値の条件に替え、替えられないものだけ L3 に残す。UI 自動化を導入する（D-EDT-13、Q-TST-02、Q-TST-04 を見直す）。2026-11-21: 道具は FlaUI（MIT）。xUnit から本物の Editor.exe を起動して操作する。範囲は部品の有無、名前、並び、有効・無効、パネル内の操作（画素は比べない）。置き場は `Tests/Editor.UiTests/`（L2）。Inspector で UI 自動化に載せるのは FR-INS-05、06、08、09 の 4 項目 | 未確認事項 U-03-1、6。道具、範囲、置き場は未確定事項 P-40-01 の推奨（2026-11-21、利用者の決定） |
| U-11（型情報） | メッセージと型情報は C++ の 1 か所を正とし、C# 側はビルド時に生成する（U-14 の決定 1。D-ECS-05、Q-EDT-11 と同じ考え方）。型情報の細目（既定値、カテゴリ、参照の種類、条件付き表示）は 3.4 節（2026-11-21）。Rendering Debugger の動的なスキーマは [29_RenderingDebugger.md](29_RenderingDebugger.md) | 未確認事項 U-11、U-14 |
| U-12 | ランタイムが止まっている間は、データの編集と保存だけ許す。Hierarchy・Inspector での編集、Undo、保存はできる。ランタイムの協力が要る操作は無効にし、「ランタイムを起動してください」と表示する | 未確認事項 U-12（決定の行） |

### 3.4 2026-11-21 に決めたこと（未確定事項の推奨。利用者の決定。D-PH-10）

| 項目 | 決定 | 出典 |
|---|---|---|
| 型情報の中身 | 既定値は C++ のフィールドの初期値から生成し、C++ の構造体の既定値と型情報の既定値が一致するテストを置く。カテゴリは、コンポーネントの `category`（Add Component のカテゴリ）とフィールドの `meta.header`。参照は `{"kind":"asset","assetType":…}` か `{"kind":"entity","requires":[…]}`。条件付き表示は `visibleIf` / `enabledIf`（1 つのフィールドとの比較と、その and / or だけ。評価はエディタ）。メタ情報は `min`、`max`、`range`、`tooltip`、`header`、`hideInInspector`、`hdr`、`showAlpha`、`unit`、`step`。ハッシュが合わないときの復旧と生成物の置き方は [21_通信と同期.md](21_通信と同期.md) | 未確定事項 25 の U-11 の項目の推奨（notes C §8.2、§8.5）。2026-11-21、利用者の決定 |
| 複数選択のときの表示 | 2 つ以上選んでいるときは「N 個のオブジェクトを選択中。複数の同時編集には対応しない」と出し、編集欄は出さない（Unity で複数編集に対応しないコンポーネントを選んだときと同じ） | 未確定事項 X-25-05 の推奨。2026-11-21、利用者の決定 |
| Tag と Layer の既定値 | Unity の既定値と同じにする。Tag: Untagged、Respawn、Finish、EditorOnly、MainCamera、Player、GameController。Layer: 0 Default、1 TransparentFX、2 Ignore Raycast、4 Water、5 UI（ほかは空き）。メインカメラは、Tag が MainCamera のカメラとする（Game View。[30_LightingとGameView.md](30_LightingとGameView.md)） | 未確定事項 X-25-06 の推奨。2026-11-21、利用者の決定 |
| LayerMask の選び方 | Unity と同じドロップダウン: Nothing、Everything と、Layer ごとのチェック | 未確定事項 X-25-06 の推奨。2026-11-21、利用者の決定 |
| Profile をファイルに書く時期 | 編集はメモリ上の Profile に入れ、Profile に未保存マーク（*）を付ける。ファイルに書くのは保存の操作（Ctrl+S）のときで、シーンと一緒に、未保存のアセット（Profile、Material）もすべて書く。Undo はメモリ上の編集を戻す。終了時の保存確認（FR-EDT-09）には未保存のアセットも含める。D-VOL-07 の「別シーンにも反映される」は、保存したあとのファイルが共有されるという意味に読む（D-SCOPE-11 の「自動保存は作らない」と合う） | 未確定事項 X-25-07 の推奨。2026-11-21、利用者の決定 |
| ヘルプ（?） | Unity のマニュアルの同名のページを、既定のブラウザで開く | 未確定事項 X-25-09 の推奨。2026-11-21、利用者の決定 |

### 3.5 2026-11-22 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-EDT-17 | エディタの仕様の抜けと食い違いを決める。この仕様書に関わるもの: (5) コンポーネントの有効チェックは `enabled` という名前の bool のフィールドで表し、ヘッダのチェックとして出す。表示名は Unity の NicifyVariableName と同じ規則で作り、ヘルプの URL はエディタの表で引く（型情報には足さない）。(6) Light の Intensity の単位は、Type ごとの単位の表をエディタに持って切り替える。(1)(3)(4) は [22_エディタ共通.md](22_エディタ共通.md)、(2) は [21_通信と同期.md](21_通信と同期.md) | 決定記録（11-22） |
| D-PH-20 | (1) 「型情報からの自動表示」（FR-INS-03）のアセット参照の型と、「基本コンポーネントの Inspector 表示」（FR-INS-05）の Mesh Renderer の Materials の行は、GUID と .meta（FR-PRJ-05）が無いと作れないので、受け入れ条件を「アセット参照フィールドの割り当て」（FR-INS-07）に移す。(2) は [24_Hierarchy.md](24_Hierarchy.md) | 決定記録（11-22） |
| D-ENG-59 | アセットの本体（Scene、Volume Profile、Material、Render Pipeline Asset）を Unity と同じ YAML にする（D-VOL-07 の「JSON」を置き換える）。形は [02_規約.md](../基盤/02_規約.md) §3.4、Profile の例は [13_Volume.md](../描画/13_Volume.md) §3.1 | 決定記録（11-22） |
| D-ENG-60 | Material は `.mat`、Render Pipeline Asset は `.renderpipeline`。Render Pipeline Asset の項目はこの仕様書の S-10 の並び。中身と読み込みの置き場所は [26_Project.md](26_Project.md) §3.5 | 決定記録（11-22） |
| D-EDT-19 | Editor.exe の起動の引数 `--select <エンティティ名>` で、`--test-scene` で読んだシーンのエンティティを選んだ状態で起動する。選ぶ UI（FR-HIE-01、FR-SV-04）より前の要件の UI テスト（FR-INS-01〜06 など）が使う（本文は [21_通信と同期.md](21_通信と同期.md) §3.4） | 決定記録（11-22） |

### 3.6 2026-11-22 の決定（作業の計画の決めたこと。D-PH-15）

| ID | 決定 | 出典 |
|---|---|---|
| D-PH-15（該当部分） | 作業の計画の「確認したいこと」を、おすすめの案で決めた。この仕様書に関わるもの: (1) Light に Shadow Type（No Shadows / Soft Shadows）、Depth Bias、Normal Bias を持たせる（Unity と同じ。FR-RND-04）。(2) Exposure のオーバーライド（FR-PP-03）ができるまでは、Camera に絞り・シャッター速度・ISO を持たせる（式は [12_描画.md](../描画/12_描画.md) の FR-RND-02）。(3) Camera に Anti-aliasing（None / TAA。既定は TAA）を持たせる（URP と同じ。FR-RND-06）。(4) S-03 の Camera と Mesh Renderer の項目と並び（S-03 の注。FR-INS-05）。(5) Profile の New は、シーンのファイルの隣のシーン名のフォルダ `Assets/Scenes/<シーン名>/`（シーンが未保存のときは `Assets/`）に「<エンティティ名> Profile.volumeprofile」を作り、Clone は元の Profile と同じフォルダに「<元の名前> 1.volumeprofile」を作る。参照はパスで持つ（D-VOL-11）。マニュアルのページが無い型の (?) は無効にする（FR-INS-06）。(6) FR-INS-08 の受け入れ条件は、この仕様書の S-09 で照らし合わせる。Alpha Clipping が有効のときだけ Threshold の行を出し（`visibleIf`。URP と同じ）、図に無いので UI 自動化の対象から外す（FR-INS-08）。(7) Render Pipeline Asset に HDR Output（Off / HDR10 / scRGB）を持たせ、Game View と、エディタ無しで動かすときのウィンドウに掛ける。Scene View は SDR のまま（FR-PP-07） | 決定記録（11-22）、作業の計画の決めたこと（FR-INS-05、FR-INS-06、FR-INS-08、FR-RND-02、FR-RND-04、FR-RND-06、FR-PP-07）。利用者の指示（2026-11-22）:「これからはすべておすすめどおりで決めて、ループしてほしい」 |

### 3.7 2026-11-23 の決定（作業の計画の整合。仮の ID）

決定記録に足すときに、本当の ID に置き換える。

| ID | 決定 | 出典 |
|---|---|---|
| D-VOL-14 | Volume のオーバーライドの型情報は、`schema.json` の `volumeOverrides` の節に、`components` と同じ形で書く。Add Component（FR-INS-04）は `components` だけを、Add Override（FR-INS-06）は `volumeOverrides` だけを一覧にする（本文は [13_Volume.md](../描画/13_Volume.md) §3.1） | 作業の計画の整合を見たエージェントの報告。D-PH-15 のおすすめの案（作業の計画の決めたこと（[FR-VOL-01](../../実装計画/03_エディタの土台とVolume/FR-VOL-01.md)）） |
| D-EDT-27 | アセット参照の並び（型情報の `ftype` が `list` で、要素が `ref`。最初は Mesh Renderer の Materials）は、Unity の配列の見せ方（要素の数、要素ごとのアセット参照の欄、「+」と「−」。並べ替えは作らない。17 の Animator の Clips と同じ）で出す。行は「アセット参照フィールドの割り当て」（FR-INS-07）で作り、そこで確かめる。型情報の `list` には要素の型（`element`）を書く | 作業の計画の整合を見たエージェントの報告で、Materials が並びなのに、並びの行を作る要件が無いことが分かった。D-PH-15 のおすすめの案（作業の計画の決めたこと（[FR-INS-07](../../実装計画/03_エディタの土台とVolume/FR-INS-07.md)）） |

### 3.8 2026-11-28 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-EDT-39 | Camera に Background Type（Skybox / Solid Color。既定は Skybox）と Background Color（既定は sRGB で R=64、G=128、B=191）を足す。Skybox のときは、シーンに空（Physically Based Sky）があれば空を描き、無ければ Background Color で塗る。Solid Color のときは、空があっても Background Color で塗る。Background Color は露出とトーンマップの影響を受けない表示色として塗る | 決定記録 D-EDT-39（2026-11-28、利用者の決定） |

### 3.9 2026-11-30 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-EDT-41 | Render Pipeline Asset の Renderer Feature ごとに、有効の印（bool。既定は true）を持たせる。YAML の `m_RendererFeatures` の各要素に `enabled` を足し、Inspector の Renderer Features の一覧にチェックボックスを置く（S-10）。有効の印が false の Feature は、パイプラインに足さない。Lighting ウィンドウの Realtime GI の Disabled は、この印が false のとき（[30_LightingとGameView.md](30_LightingとGameView.md)） | 決定記録 D-EDT-41（2026-11-30） |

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
|  |   [x] Mode            [AgX                   v]        |  |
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
- Profile は共有アセット。変更はアセットに保存され、同じ Profile を使う別シーンにも反映される（D-VOL-07）。ファイルに書くのは保存の操作のとき（3.4 節）。
- Add Override は検索付きのポップアップ。追加済みの型は (added) と灰色で示す。カテゴリの中身は下の表。

| カテゴリ | 中身 |
|---|---|
| Post-processing | URP 6.7 の 18 種（D-PP-05 の表） |
| Lighting | Screen Space Ambient Occlusion、Screen Space Reflection、Surface Cache Global Illumination |
| Sky | Physically Based Sky |
| Exposure | Exposure |

- [New] は `Assets/Scenes/<シーン名>/`（シーンが未保存のときは `Assets/`）に「<エンティティ名> Profile.volumeprofile」を作り、[Clone] は元の Profile と同じフォルダに「<元の名前> 1.volumeprofile」を作る（3.6 節）。
- マニュアルのページが無い型（Unity に無いオーバーライドなど）の (?) は無効にする（3.6 節）。
- それぞれのオーバーライドは、その機能を作るときに一覧に足す。図は、Surface Cache GI まで作ったあとの例。Volume の Inspector（FR-INS-06）を作った時点で選べるのは、テスト用のダミーオーバーライド 2 種（`DummyOverrideA`、`DummyOverrideB`。カテゴリは Post-processing）だけ。ダミーは、本物のオーバーライドを足したあとも、Release の Editor.exe でも一覧に出し続ける（「テスト用ダミーオーバーライド」FR-VOL-03。[13_Volume.md](../描画/13_Volume.md)）。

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
|   Shadow Type [Soft Shadows              v]                  |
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

- ヘッダ: Active、名前、Static、Tag、Layer（FR-INS-01）。Static と Tag / Layer の使い道は Q-PLC-04、Q-PLC-05。Tag と Layer の既定値は 3.4 節。
- Transform の XYZ は軸ラベル付きの数値欄。
- Light の Intensity は物理単位（Directional は lux、Point / Spot は lm / cd。D-CNV-04）。Type によって単位と項目（Range、Spot Angle など）が変わる。単位は、Type ごとの単位の表をエディタに持って切り替える（D-EDT-17）。
- Add Component は検索とカテゴリ付き。追加済みのものは (added) と灰色。Skinned Mesh Renderer は「セルルック、スキニング、アニメーション」を作るときに、Reflection Probe は「大気散乱の空と環境光」（FR-RND-05）を作るときに、一覧に足す。Clip Key Input（項目なし）と Orbit Camera（項目は Target）は、「キーでのクリップの切り替え」（FR-PLAY-02）と「再生中のカメラ」（FR-PLAY-03）を作るときに一覧に足す（[31_再生中の入力とカメラ.md](31_再生中の入力とカメラ.md)。未確定事項 P-31-03 の推奨。2026-11-21、利用者の決定）。
- Light の Shadow Type は No Shadows / Soft Shadows（Unity と同じ名前）。Depth Bias と Normal Bias は Shadow Type の下に並べ、「影（CSM・シャドウアトラス）」（FR-RND-04）を作るときに足す（3.6 節）。
- Camera の項目は、Unity の名前で Background Type（Skybox / Solid Color。既定は Skybox）、Background Color（既定は sRGB で R=64、G=128、B=191。D-EDT-39）、Projection、Field Of View、Clipping Planes（Near、Far）、Volume Mask の順。表示名は FR-INS-02 の Nicify の規則で作る。Anti-aliasing（None / TAA。既定は TAA）は「TAA とジッタ」（FR-RND-06）を作るときに、絞り・シャッター速度・ISO は「固定露出と暫定トーンマップ」（FR-RND-02）を作るときに足す（絞り・シャッター速度・ISO は、「Exposure（自動・物理カメラ）」（FR-PP-03）で Camera に保持し、Exposure の Physical Camera モードが描画対象のカメラから読む（D-DOC-119））。Mesh Renderer の項目は Materials（Material のアセット参照の並び。Unity の配列の見せ方で出す。表示は「GUID と .meta」（FR-PRJ-05）のあとの「アセット参照フィールドの割り当て」（FR-INS-07）。D-EDT-27）。ほかの項目は、それぞれの機能を作るときに足す（3.6 節）。
- Camera は Volume Mask（LayerMask。既定は全 Layer。選び方は 3.4 節の「LayerMask の選び方」）を持つ。Volume は、カメラの Volume Mask に、Volume のエンティティの Layer が含まれるときだけ効く（[13_Volume.md](../描画/13_Volume.md) §3.2。未確定事項 X-13-01 の推奨。2026-11-21、利用者の決定）。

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
|   HDR Output            [Off                   v]            |
|   Render Scale          [==============o]  1.0               |
|   Upscaler Priority     (--)                                 |
| v Shadows                                                    |
|   Max Distance          [150      ]  m                       |
|   Cascade Count         [4        ]                          |
|   Resolution            [2048                  v]            |
| v Post-processing                                            |
|   Grading Mode          [High Dynamic Range    v]            |
|   LUT Size              [32       ]                          |
| v Volumes                                                    |
|   Default Volume Profile (o) [DefaultVolumeProfile  ]        |
| v Toon                                                       |
|   Toon: Receive SSAO    [ ]                                  |
|   Toon: Receive SSR     [ ]                                  |
| v Renderer Features                                          |
|   [x] Toon (MToon)                                           |
|   [x] Surface Cache GI                                       |
|   [ Add Renderer Feature ]                                   |
+--------------------------------------------------------------+
```

- URP Asset に相当するアセット。Renderer Features の一覧に、トゥーンと SCGI の RenderFeature が並ぶ（D-RG-05）。それぞれ、「セルルック、スキニング、アニメーション」と「Surface Cache GI」を作るときに足す。
- Renderer Features の各行のチェック（図の `[x]`）は、その Feature の有効の印（YAML の `m_RendererFeatures` の各要素の `enabled`。既定は true）。外した Feature はパイプラインに足さない（描かない）。Lighting ウィンドウの Realtime GI の Disabled は、この印が false のとき（D-EDT-41。2026-11-30 に足した）。
- 値は例。Upscaler Priority（図の `(--)`）は、「アップスケーラの選択」（FR-RND-08）を作るときに足す（D-RND-08）。
- Default Volume Profile は、Volume の Default Profile（Unity 6 の Default Volume Profile 相当。D-VOL-06）を指すアセット参照の欄（FR-INS-07）。中身は Exposure と Tonemapping（PBR Neutral）だけ（[13_Volume.md](../描画/13_Volume.md) §3.2。未確定事項 X-13-03 の推奨。2026-11-21、利用者の決定）。02 の S-10 には無い欄で、2026-11-21 に足した。
- HDR Output（Off / HDR10 / scRGB）は、Game View と、エディタ無しで動かすときのウィンドウに掛ける。Scene View は SDR のまま。「AgX・HDR 出力」を作るときに足す（[14_ポストプロセス.md](../描画/14_ポストプロセス.md) の FR-PP-07。3.6 節）。02 の S-10 には無い欄で、2026-11-22 に足した。
- 「Toon: Receive SSAO」「Toon: Receive SSR」は、トゥーンの画素に SSAO と SSR を掛けるかの bool。既定は両方 false（掛けない）。マテリアルと Volume には置かない（[16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md) §2 の注。未確定事項 N-16-04 の推奨。2026-11-21、利用者の決定）。02 の S-10 には無い欄で、2026-11-21 に足した。判定は「GTAO と SSR」（FR-RND-07。[12_描画.md](../描画/12_描画.md)）。

## 5. 他の仕様書への依存

- [01_概要と範囲.md](../基盤/01_概要と範囲.md): 範囲、完成の定義
- [02_規約.md](../基盤/02_規約.md): 光の単位（D-CNV-04）、Smoothness（D-CNV-05）、名前の規則（D-CNV-06）
- [12_描画.md](../描画/12_描画.md): Lit マテリアル、Render Pipeline Asset の中身（FR-INS-08、09 の対象）
- [13_Volume.md](../描画/13_Volume.md): Volume のコア、ブレンド、Profile のファイル（Unity と同じ YAML。FR-VOL-01〜03）。FR-INS-06 の対象
- [14_ポストプロセス.md](../描画/14_ポストプロセス.md): Add Override に並ぶ 18 種、カーブ（FR-INS-10）
- [16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md): MToon の Inspector（FR-TOON-07）、Render Pipeline Asset の「Toon: Receive SSAO / SSR」
- [31_再生中の入力とカメラ.md](31_再生中の入力とカメラ.md): Add Component の一覧の Clip Key Input と Orbit Camera
- [17_アニメーションと時刻.md](../キャラクター/17_アニメーションと時刻.md): Time Of Day の Inspector（Orbit Tilt。度、0〜89、既定 35。未確定事項 N-17-02 の推奨（2026-11-21、利用者の決定））、Animator の Inspector（Clips は Unity の配列の見せ方: 要素の数、要素ごとのアセット参照の欄（FR-INS-07）、「+」と「−」。並べ替えは作らない）。図は 17 の S-16
- [20_ECS.md](../基盤/20_ECS.md): コンポーネントの型情報（FR-ECS-05。Reflection）、エンティティ ID
- [21_通信と同期.md](21_通信と同期.md): 編集の送信、型情報のハッシュ比較（FR-EDT-16）、ランタイム停止時の動作
- [22_エディタ共通.md](22_エディタ共通.md): 型情報の書き出しと読み込み（FR-EDT-02）、Undo（FR-EDT-08）、属性による登録（FR-EDT-11）
- [24_Hierarchy.md](24_Hierarchy.md): 選択の共有
- [26_Project.md](26_Project.md): アセット参照のフィールドの割り当て先、Profile の保存先（GUID）
- [30_LightingとGameView.md](30_LightingとGameView.md): Lighting ウィンドウの Edit in Inspector
- [32_Prefab.md](32_Prefab.md): インスタンスの Prefab の行（Open、Select、Overrides）、上書きの太字、Apply と Revert のメニュー
- [40_検証.md](../品質/40_検証.md): ViewModel テスト、UI 自動化（U-03-6。FlaUI）

## 6. 未確定事項

未確定の項目は無い（2026-11-21 にすべて決め、未確定事項のファイルを消した）。
