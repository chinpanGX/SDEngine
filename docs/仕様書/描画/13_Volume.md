# 13 Volume フレームワーク

| 項目 | 内容 |
|---|---|
| 対象 | Unity の Global / Local Volume を再現する Volume フレームワーク（`Volume`、`VolumeProfile`、`VolumeComponent`、`VolumeParameter<T>`、`VolumeManager`、`VolumeStack`）、ブレンド、Profile の保存 |
| 状態 | 確定（未確定事項 の項目は、2026-11-21 にすべて決めた） |
| 版 | v0.1（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映。2026-11-22: パラメータ型に Vector2 を足し、Curve の補間と、Box と Sphere の大きさを書いた。D-VOL-12）（2026-11-22: Vector2 の補間を足した。D-VOL-13）（2026-11-22: テスト用ダミーオーバーライドの名前とカテゴリ、Release でも Add Override に出すことを書いた。D-PH-15）（2026-11-22: Profile のファイルを JSON から Unity と同じ YAML にし、例を書き直した。版を `serializedVersion` にした。D-ENG-59）（2026-11-22: Profile の例を YAML の細部の決定に合わせた（パラメータは `m_OverrideState` と `m_Value`、bool は 0 / 1、enum は整数、色とベクトルは `{r, g, b, a}` と `{x, y}`）。enum の表記と Color の形式の行を置き換えた。D-ENG-61）（2026-11-22: enum の値の振り方と Curve の書き方を決めた。D-ENG-62）（2026-11-23: オーバーライドの型情報を `schema.json` の `volumeOverrides` の節に、コンポーネントと分けて書くことにした（Add Component と Add Override を分ける）。D-VOL-14）（2026-11-23: ダミーの Vector4 は FR-PP-04 で確かめ、Texture パラメータを GUID 参照に替える要件を FR-INS-07 にした。D-VOL-16、D-EDT-33） |
| 作成日 | 2026-11-20 |
| 出典 | [01_requirements.md](../../1次情報/草案/01_requirements.md) §5（FR-VOL-01〜04）、[03_decisions.md](../../1次情報/草案/03_decisions.md) §8（D-VOL-01〜10）・D-SCOPE-02・D-SCOPE-13・D-PH-04・D-TST-04、[04_open_issues.md](../../1次情報/草案/04_open_issues.md) Q-PLC-04（決定済み → 06 §3.2）、[未確認事項.md](../../1次情報/草案/未確認事項.md) U-02、[決定記録](../../1次情報/決定記録.md)（D-VOL-12、D-VOL-13、D-PH-15、D-ENG-59、D-ENG-61、D-ENG-62、D-VOL-14）、作業の計画の決めたこと（[FR-VOL-01](../../実装計画/03_エディタの土台とVolume/FR-VOL-01.md)、[FR-VOL-03](../../実装計画/03_エディタの土台とVolume/FR-VOL-03.md)） |

優先順位は 03 > 06 > 01 > 02 > 00（U-06）。この仕様書は、利用者が確定した内容だけを書く。

## 1. 目的と範囲

### 作る

- Unity の Global / Local Volume を、同じクラス名・同じブレンド式で再現し、ポストプロセスなどを Volume で付け替えられるようにする（D-SCOPE-02）
- パラメータ型一式（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve、Vector2、Vector4。Vector2 は D-VOL-12、Vector4 は D-VOL-15）
- `Volume` コンポーネント（Global / Local、Box / Sphere。Box は center と size、Sphere は center と radius。D-VOL-12）、Default Profile、Profile の保存と読み込み（Unity と同じ YAML。D-ENG-59）
- 効果が 0 のコンポーネントをパスごと飛ばす仕組み（D-VOL-08）
- テスト用のダミーのオーバーライド 2 種（FR-VOL-03）

### 作らない

- Volume の ⋮ メニューの Copy / Paste Settings、Show Additional Properties（D-VOL-09、D-SCOPE-13）。⋮ メニューは Reset と Remove だけ
- Local の形状に Collider を使うこと。本家の Collider の代わりに Box / Sphere を持つ（D-VOL-05）
- Prefab、複数シーンの同時編集（D-SCOPE-10）。Profile は共有アセットで、同じ Profile を使う別シーンにも変更が反映される（D-VOL-07）

## 2. 要件

読み方（共通）:

- 優先度は、利用者が「草案の全範囲が完成」と決めた（D-SCOPE-14）ので、この表の項目はすべて「必須」。
- 許容値は D-TST-04: Volume のブレンド（CPU）は期待値との差 ≤ 1e-5。シリアライズの往復は差分が完全一致。
- Volume のコア（FR-VOL-01）と Inspector（FR-VOL-02、FR-INS-06）は、「PBR ライティングと影」より前に作る（D-PH-04。変更しない）。作る順番は [実装計画](../../実装計画/README.md)。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Volume のコア | Volume のコア: パラメータ型一式（D-VOL-02）、VolumeComponent の自己登録、VolumeProfile、VolumeManager と VolumeStack、ブレンド（D-VOL-03）、Default Profile、`Volume` コンポーネント（Global / Local、Box / Sphere。Box は center と size（既定 1, 1, 1）、Sphere は center と radius（既定 0.5）。D-VOL-12）。オーバーライドの型情報は、`schema.json` の `volumeOverrides` の節に、コンポーネント（`components`）と分けて書く（D-VOL-14） | 必須 | 確定: CPU テスト: Global と Local の重なり、priority（同じ priority は登録順）、weight、blendDistance（カメラの位置から測る。形状までの距離は Transform の回転と拡大も含めて測る。D-VOL-12）、override の有無、カメラの Volume Mask と Volume の Layer による絞り込み、有効チェックを外した Volume が効かないこと（誤差 ≤ 1e-5。§3.2） | 01 §5、D-VOL-01〜06、D-VOL-12、未確定事項 X-13-01、X-13-02 の推奨（2026-11-21、利用者の決定） | FR-VOL-01 |
| Volume Profile の保存と読み込み | Profile の保存と読み込み（D-VOL-07。形式は D-ENG-59 で JSON から Unity と同じ YAML に置き換えた。§3.1 の例）。拡張子は `.volumeprofile`。編集はメモリ上の Profile に入れ、ファイルに書くのは保存の操作（Ctrl+S）のとき。GUID は `.meta` だけに持ち、表記はハイフンなし、小文字の 16 進数 32 桁（§3.2） | 必須 | 確定: 編集 → 保存 → 読み込みの往復で差分がない（完全一致。D-TST-04） | 01 §5、D-VOL-07、未確定事項 X-13-05、X-25-07 の推奨（2026-11-21、利用者の決定）、D-ENG-59 | FR-VOL-02 |
| テスト用ダミーオーバーライド | テスト用のダミーオーバーライド 2 種。名前は `DummyOverrideA` と `DummyOverrideB`、カテゴリは Post-processing（新しいカテゴリは作らない）。本物のオーバーライドを足したあとも、Release の Editor.exe でも Add Override に出し続ける | 必須 | 確定: 編集と保存ができる（保存の往復は完全一致）。ViewModel テストで、Add Override の候補一覧にダミー 2 種が含まれる。追加 → 値の編集 → 保存 → 読み込みの往復で、値が完全一致する。ダミー 2 種で、D-VOL-02 の型（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve、Vector2、Vector4。Vector2 は D-VOL-12、Vector4 は D-VOL-15 で足した）をすべて使う。Vector4 は、足すカラーグレーディング効果（FR-PP-04）でダミーに足して確かめ、この要件の番では残りの 9 型で判定する（D-VOL-16）。Add Override のメニューに出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。画素は比べない）で確かめる | 01 §5、D-VOL-10、未確定事項 X-13-04 の推奨（2026-11-21、利用者の決定）。UI 自動化の道具は FlaUI。作業の計画の決めたこと（FR-VOL-03。D-PH-15） | FR-VOL-03 |
| 無効な効果のパス省略 | 効果が 0 のコンポーネント（`IsActive()` が false）は、そのパスごと飛ばす | 必須 | 確定: 該当パスが RenderGraph に入らないことを確かめる | 01 §5、D-VOL-08 | FR-VOL-04 |

Volume の Inspector は FR-INS-06（[25_Inspector.md](../エディタ/25_Inspector.md)）、Volume のデバッグ表示は FR-DBG-06（[29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)）、Local Volume の形状とブレンド距離のギズモは FR-SV-07（[23_SceneView.md](../エディタ/23_SceneView.md)）、Volume の作成メニューは FR-HIE-03（[24_Hierarchy.md](../エディタ/24_Hierarchy.md)）。

## 3. 決定事項

### 3.1 Volume フレームワーク（D-VOL。03 §8）

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-VOL-01 | クラス名は Unity と同じ: `Volume` / `VolumeProfile` / `VolumeComponent` / `VolumeParameter<T>` / `VolumeManager` / `VolumeStack` | | 11-18 |
| D-VOL-02 | パラメータ型: Float、ClampedFloat（スライダー）、MinFloat（下限付き）、Color（HDR とアルファの指定）、Bool、Enum、Texture、Curve | | 11-18（D-VOL-12 で Vector2 を足した） |
| D-VOL-03 | ブレンドは Unity と同じ式（下のコード） | | 11-18 |
| D-VOL-04 | 補間: float と Color は lerp。bool、enum、texture は t > 0 のとき置き換える | | 11-18（D-VOL-12 で Curve の補間を、D-VOL-13 で Vector2 の補間を足した） |
| D-VOL-05 | `Volume` コンポーネント: Mode（Global / Local）、Blend Distance（Local のみ）、Weight（0〜1）、Priority、Profile。Local の形状は Box / Sphere（本家の Collider の代わり） | | 11-18（D-VOL-12 で Box と Sphere の大きさを決めた） |
| D-VOL-06 | Default Profile（Unity 6 の Default Volume Profile 相当）を持つ | | 11-18 |
| D-VOL-07 | Profile は JSON のアセット（下の例）。共有アセットなので、変更は同じ Profile を使う別シーンにも反映される。「JSON のアセット」は D-ENG-59 で置き換えた（Unity と同じ YAML。下の例） | Unity と同じ | 11-18（形式は 11-22 に D-ENG-59 で置き換えた） |
| D-VOL-08 | 効果が 0 のコンポーネント（`IsActive()` が false）はパスごと飛ばす | | 11-18 |
| D-VOL-09 | Volume の Inspector は 02_wireframes.md の S-02 の通り。⋮ メニューは Reset と Remove だけで、Copy / Paste Settings は作らない（D-SCOPE-13） | 機能の振り分け（D-EDT-11）に合わせる | 11-19 |
| D-VOL-10 | Add Override のカテゴリは Post-processing / Lighting / Sky / Exposure。追加済みの型は灰色にする | | 11-18 |
| D-VOL-11 | GUID と .meta（FR-PRJ-05）ができるまで、Volume は Profile をファイルのパスで指す。FR-PRJ-05 ができたら GUID で指すように替え、パスで保存したシーンは読み込むときに GUID に直す | 「Volume の Inspector」（FR-INS-06）は GUID より前に作るため。利用者の決定 | 11-21 |
| D-VOL-12 | パラメータの型に `Vector2` を足す（D-VOL-02 に足す）。Curve の補間は、t > 0 のとき置き換える形にする（D-VOL-04 に足す。「カラーグレーディング効果」FR-PP-04 で Unity との差を見直す）。Box と Sphere の大きさは Unity の Collider と同じく、Box は center と size（既定 1, 1, 1）、Sphere は center と radius（既定 0.5）で、距離は Transform の回転と拡大も含めて測る | Vector2 は Vignette の center のため。作業の計画で、D-VOL-02 と D-VOL-07 の食い違い、D-VOL-04 の抜けが分かった。利用者の指示（2026-11-22）:「これからはすべておすすめどおりで決めて」 | 決定記録（11-22） |
| D-VOL-13 | Vector2 は、float と同じく成分ごとに lerp で補間する | 決定記録（11-22） | 11-22 |
| D-VOL-14 | Volume のオーバーライド（`VolumeComponent` の派生）の型情報は、`schema.json` の `volumeOverrides` の節に、コンポーネントの `components` と同じ形（`type`、`category`、`classId`（114）、`serializedVersion`、`formerNames`、`fields`）で書く。パラメータのフィールドは `ftype` が値の型（ClampedFloat は `range`、MinFloat は `min` のメタ情報、Texture は `ref`）で、既定値は `{"override", "value"}` の形。オーバーライドの active は Profile のドキュメントの `m_Active` で持ち、フィールドにしない。自己登録のマクロは、RenderPipeline のオーバーライドの登録と、Core の型情報の登録（コンポーネントとは別の一覧）の両方に入れる。`category` は D-VOL-10 の 4 つのどれかで、型名はコンポーネントと重ねない（登録の時点で止める）。Add Component は `components` だけを、Add Override は `volumeOverrides` だけを一覧にする | 作業の計画の整合を見たエージェントの報告で、オーバーライドを `schema.json` に載せる道筋が無く、コンポーネントとして登録すると Add Component の一覧に混ざることが分かった。D-PH-15 のおすすめの案で決めた（作業の計画の決めたこと（FR-VOL-01））。仮の ID（決定記録に足すときに置き換える） | 11-23 |
| D-PH-15（該当部分） | テスト用ダミーオーバーライド（FR-VOL-03）の名前は `DummyOverrideA` と `DummyOverrideB`、カテゴリは既存の Post-processing（D-VOL-10 の 4 つに 5 つ目を足さない）。本物のオーバーライドを足したあとも、Add Override に出し続ける（受け入れ条件の UI 自動化を Release の Editor.exe でも回すため） | 作業の計画の「確認したいこと」を、おすすめの案で決めた（作業の計画の決めたこと（FR-VOL-03））。利用者の指示（2026-11-22）:「これからはすべておすすめどおりで決めて、ループしてほしい」。決定記録（11-22） | 11-22 |

| D-VOL-15 | パラメータ型に Vector4 を足す。成分ごとに lerp で補間し、ファイルでは `{x: , y: , z: , w: }` と書く。Lift Gamma Gain と Shadows Midtones Highlights の各色は xyz が色、w が全体の明るさのずれ。テスト用ダミーにも Vector4 を足す | 決定記録（11-23）、FR-PP-04 | 11-23 |
| D-VOL-16 | テスト用ダミーオーバーライド（FR-VOL-03）の「型をすべて使う」は、FR-VOL-03 の番では Vector4 を除く 9 型で判定し、FR-PP-04 でダミーに Vector4 を足して 10 型に広げる | 決定記録（11-23）。利用者の決定 |
| D-EDT-33 | Texture パラメータを GUID 参照（D-EDT-32 (2)）に替えるのは FR-INS-07。それまではパスで持つ。Profile の欄は FR-PRJ-05 で替える | 決定記録（11-23）。利用者の決定 |

ブレンド（D-VOL-03）:

```text
1. stack の全パラメータを既定値に戻す（Default Profile があればそれで上書き）
2. 対象の Volume を priority の昇順に並べる（後に適用したものが勝つ）
3. for volume in volumes:
     if !enabled || profile == null || weight <= 0: continue
     if Global:
         t = weight
     else:
         d2 = (形状までの最短距離)^2   // 内側なら 0
         b2 = blendDistance^2
         if d2 > b2: continue
         t = weight * (b2 > 0 ? 1 - d2 / b2 : 1)
     for comp in profile.components where comp.active:
         s = stack.Get(comp.type)
         for (sp, vp) in zip(s.params, comp.params) where vp.overrideState:
             sp.Interp(sp, vp, t)    // float / Color は lerp、bool / enum は t > 0 で置換
4. PostProcess / GI / Sky の各パスは stack から値を読む
```

Profile の例（D-VOL-07 の例を、D-ENG-59 の形に書き直したもの）:

```yaml
%YAML 1.1
%TAG !u! tag:unity3d.com,2011:
--- !u!114 &11400000
MonoBehaviour:
  serializedVersion: 1
  m_TypeName: VolumeProfile
  components:
  - {fileID: 7203148829351904262}
  - {fileID: 1874556102948351738}
--- !u!114 &7203148829351904262
MonoBehaviour:
  serializedVersion: 1
  m_TypeName: Tonemapping
  m_Active: 1
  m_Mode:
    m_OverrideState: 1
    m_Value: 3
--- !u!114 &1874556102948351738
MonoBehaviour:
  serializedVersion: 1
  m_TypeName: Vignette
  m_Active: 1
  m_Color:
    m_OverrideState: 0
    m_Value: {r: 0, g: 0, b: 0, a: 1}
  m_Center:
    m_OverrideState: 0
    m_Value: {x: 0.5, y: 0.5}
  m_Intensity:
    m_OverrideState: 1
    m_Value: 0.1
  m_Smoothness:
    m_OverrideState: 1
    m_Value: 0.25
  m_Rounded:
    m_OverrideState: 0
    m_Value: 0
```

この YAML は例（D-VOL-07 の「下の例」を、D-ENG-59 で JSON から YAML に置き換えた）。形は D-ENG-59: Profile のドキュメント（主のオブジェクト。fileID は Unity と同じ 11400000）の `components` にオーバーライドの fileID を並べ、オーバーライド 1 つにつき 1 ドキュメントにする。Volume Profile もオーバーライドも Unity に無い型なので、クラス ID は 114 で、型名を `m_TypeName` に持つ。オーバーライドの fileID は型名の hash64（例の数は例で、計算した値ではない）。項目の名前は型情報の名前に `m_` を付け、先頭を大文字にする（D-ENG-59 (C)）。ただし、パラメータの中身は Unity と同じ `m_OverrideState`（オーバーライドのチェック）と `m_Value`（値）で、Profile の `components` には `m_` を付けない（D-ENG-61 (2)）。最上位の鍵は `MonoBehaviour:`（D-ENG-61 (3)）。値は Unity と同じ書き方で、bool は 0 / 1、enum は整数、色は `{r: , g: , b: , a: }`、ベクトルは `{x: , y: }` の形（D-ENG-61 (1)）。enum の整数は宣言の順に 0 から振り、振り直さない（D-ENG-62 (1)）。例の Tonemapping の Mode の `3` は、D-PP-03 の並び（None / Neutral / ACES / ACES 2.0 / AgX / PBR Neutral）の ACES 2.0。Curve は Unity の AnimationCurve の形（`m_Curve` の下にキーごとの `time`、`value`、`inSlope`、`outSlope`、と `m_PreInfinity`、`m_PostInfinity`。D-ENG-62 (8)）。版は、ドキュメントごとの `serializedVersion`（U-11 の `schemaVersion` を置き換えた）。03 の例は本体に `guid` を持つが、D-ENG-10 に従い本体には持たない（§3.2）。ファイルの細目は §3.2。 Texture パラメータの `m_Value` は `{fileID, guid, type: 3}` で書き、Texture 本体の `fileID` は `0` とする。C++ では `AssetRef`（GUID と `fileID`）で持ち、型情報は `ftype: ref`、`assetType: Texture` とする。ランタイムは従来のパス文字列を `AssetRegistry` で GUID に引き直し、引けなければ無参照とする（アセット参照フィールドの割り当て（FR-INS-07）、D-PH-31 による自己解決、`4462be1`）。

ブレンドのコードの読み方（§3.2 の決定による）:

- `enabled` は、コンポーネントの有効チェック（Inspector のヘッダのチェック。全コンポーネント共通。FR-INS-02）。
- 「対象の Volume」は、カメラの Volume Mask に、Volume のエンティティの Layer が含まれるもの。
- 「形状までの最短距離」は、カメラの位置から測る。Stack はカメラごとに持つ。
- 形状は、Box が center と size（既定 1, 1, 1）、Sphere が center と radius（既定 0.5）。Unity の Collider と同じく、距離は Transform の回転と拡大も含めて測る（D-VOL-12）。
- Curve は、t > 0 のとき置き換える（D-VOL-12。Unity との差は「カラーグレーディング効果」FR-PP-04 で見直す）。
- Vector2 は、float と同じく成分ごとに lerp で補間する（D-VOL-13）。
- 「priority の昇順」は安定ソートで、同じ priority は登録順（Volume が有効になった順）を保つ。

### 3.2 未確定事項の決定（2026-11-21）

| 項目 | 決定 | 理由・根拠 | 日付 | 出典 |
|---|---|---|---|---|
| `enabled` の出どころ | D-VOL-03 の `enabled` は、コンポーネントの有効チェック（Inspector のヘッダのチェック。全コンポーネント共通）を指す。`Volume` に別のフィールドは足さない | コンポーネントの折りたたみヘッダ（FR-INS-02）に有効チェックがある。Unity の Behaviour.enabled と同じ | 11-21 | 未確定事項 X-13-01 の推奨（2026-11-21、利用者の決定） |
| LayerMask の置き場所 | カメラに Volume Mask（LayerMask。既定は全 Layer）を足し、Volume はそのエンティティの Layer で絞る。`Volume` のフィールド（D-VOL-05）には足さない | Q-PLC-04（Layer は Volume の LayerMask に使う）を正とし、Unity の URP のカメラの Volume Mask と同じ形にする（D-SCOPE-02、D-CNV-06） | 11-21 | 未確定事項 X-13-01 の推奨（2026-11-21、利用者の決定） |
| ブレンドの距離の基準点 | カメラの位置から測る。Stack はカメラごとに持つ。別に指定できるトリガー（Unity の Volume Trigger）は作らない | Unity の既定はカメラ自身（D-SCOPE-02）。FR-DBG-06 はカメラを選ぶと影響する Volume を出す | 11-21 | 未確定事項 X-13-02 の推奨（2026-11-21、利用者の決定） |
| 同じ priority の順序 | 安定ソートで、Volume が有効になった順（登録順）を保つ。シーンを読み込んだときは、シーンファイルの並び順で登録する | Unity の VolumeManager と同じ。決定的になり、CPU テストの期待値が作れる | 11-21 | 未確定事項 X-13-02 の推奨（2026-11-21、利用者の決定） |
| Default Profile の置き場所 | Render Pipeline Asset（FR-INS-09、S-10）に Default Volume Profile のフィールドを持たせる | Project Settings は作らない（D-SCOPE-13）。Unity 6 でも URP の設定側が持つ | 11-21 | 未確定事項 X-13-03 の推奨（2026-11-21、利用者の決定） |
| Default Profile の中身 | Exposure と Tonemapping（PBR Neutral）だけを入れる | 物理単位のライト（D-CNV-04）では、露出が無いと白く飛ぶ。PBR Neutral はセルルックの色を崩しにくい（D-PP-06） | 11-21 | 未確定事項 X-13-03 の推奨（2026-11-21、利用者の決定） |
| Profile の拡張子 | `.volumeprofile` | DX12_Engine_Plan.md §6.2 の表記に揃える | 11-21 | 未確定事項 X-13-05 の推奨（2026-11-21、利用者の決定） |
| Profile の GUID の置き場所 | GUID は `.meta` だけに持ち、Profile の本体には持たない（D-VOL-07 の例の `guid` を消す）。`.meta` ができるまではパスで指す（D-VOL-11） | D-ENG-10〜13 を正とする | 11-21 | 未確定事項 X-13-05 の推奨（2026-11-21、利用者の決定） |
| GUID の表記 | ハイフンなし、小文字の 16 進数 32 桁（Unity と同じ）。Profile の本体がほかのアセットを GUID で指すときも同じ表記（指し方は D-ENG-59 の `{fileID, guid, type}`）。D-VOL-07 の `"6f1c2a9e-..."` のハイフン区切りは例で、表記を決めたものではない | D-ENG-11（D-VOL-07 より新しい）。本文は [02_規約.md](../基盤/02_規約.md) の「GUID の表記」と [26_Project.md](../エディタ/26_Project.md) | 11-21 | 未確定事項 P-02-04、X-26-06 の推奨（2026-11-21、利用者の決定） |
| Profile をファイルに書く時期 | 編集はメモリ上の Profile に入れ、Profile に未保存マーク（*）を付ける。ファイルに書くのは保存の操作（Ctrl+S）のときで、シーンと一緒に、未保存のアセットもすべて書く。Undo はメモリ上の編集を戻す。終了時の保存確認（FR-EDT-09）には未保存のアセットも含める。D-VOL-07 の「別シーンにも反映される」は、保存したあとのファイルが共有されるという意味に読む | D-SCOPE-11 の「自動保存は作らない」と合う。本文は [25_Inspector.md](../エディタ/25_Inspector.md) 3.4 節 | 11-21 | 未確定事項 X-25-07 の推奨（2026-11-21、利用者の決定） |
| enum の表記 | enum はメンバー名の文字列で保存する（例 `"ACES2"`）。表示名（「ACES 2.0」）とは分ける。D-ENG-61 (1) で、Unity と同じ整数に置き換えた（表示名と分けることは変わらない） | D-VOL-07 の例に合う。数値より、メンバーの並び替えに強い | 11-21 | 未確定事項 X-13-05 の推奨（2026-11-21、利用者の決定） |
| Color の形式 | リニアの float 4 つ `[r, g, b, a]`。HDR では 1 を超えてよい。Inspector の表示は sRGB に変換する。ファイルの書き方は D-ENG-61 (1) で、Unity と同じ `{r: , g: , b: , a: }` に置き換えた（リニアで 1 を超えてよいことは変わらない） | D-VOL-02（HDR の指定がある）。ライティングはリニアで計算する（D-CNV-03） | 11-21 | 未確定事項 X-13-05 の推奨（2026-11-21、利用者の決定） |
| Curve の保存形式 | キーの配列 `[{ "time", "value", "inTangent", "outTangent" }]` と、前後の繰り返しの方式（`preWrap`、`postWrap`）。Unity の AnimationCurve のキーに合わせる（weighted は持たない）。ファイルの書き方は D-ENG-62 (8) で、Unity と同じ `m_Curve`（キーの `time`、`value`、`inSlope`、`outSlope`）と `m_PreInfinity`、`m_PostInfinity` にした（weighted を持たないことは変わらない） | D-CNV-06、D-SCOPE-02 | 11-21 | 未確定事項 X-13-05 の推奨（2026-11-21、利用者の決定） |
| Profile の schemaVersion | Profile の JSON の先頭に `schemaVersion`（整数）を持つ。シーン JSON と同じ扱い。D-ENG-59 で、Unity と同じドキュメントごとの `serializedVersion` に置き換えた（シーンと同じ扱いは変わらない） | U-11 の決定 3、D-ENG-59 | 11-21 | 未確定事項 X-13-05 の推奨（2026-11-21、利用者の決定） |

### 3.3 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-SCOPE-02 | Unity の Global / Local Volume を同じクラス名・同じブレンド式で再現し、ポストプロセスなどを Volume で付け替えられるようにする。Unity で作った設定値の感覚をそのまま使える | 11-18 | 03 §2 |
| D-PH-04 | Volume のコアと Inspector は「PBR ライティングと影」より前に作る。早く見た目に到達するため。変更しない（2026-11-20 に確認） | 11-18 | 03 §14、未確認事項「確認済み」 |
| Q-PLC-04 | Tag と Layer の扱い: Layer は Volume の LayerMask に使う。一覧は固定の既定値にする（Project Settings は作らない。D-SCOPE-13）。推奨案の採用（06 §3.2）。「エディタの土台」の Inspector と、Volume のコア（FR-VOL-01）がこれを使う。LayerMask は、カメラの Volume Mask として持つ（§3.2） | 11-20 | 04 §4、06 §3.2 |
| D-DBG-05 | Volume パネルは、各 Volume の重みとブレンド後の値を示す（本文は [29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)） | 11-19 | 03 §13 |
| D-ENG-10 | Scene と Profile は JSON。ファイル監視で Profile をホットリロードする（本文は [10_RHI.md](10_RHI.md)、[26_Project.md](../エディタ/26_Project.md)）。「Scene と Profile は JSON」は D-ENG-59 で置き換えた | 11-18 | 03 §4 |
| D-ENG-59 | アセットの本体（Scene、Volume Profile、Material、Render Pipeline Asset）を Unity と同じ YAML にする（D-ENG-10 と D-VOL-07 の「JSON」を置き換える）。Volume Profile は、Profile のドキュメント（`components` にオーバーライドの fileID の並び）と、オーバーライド 1 つにつき 1 ドキュメント。主のオブジェクトの fileID は 11400000、オーバーライドの fileID は型名の hash64。`.meta` のインポータは `NativeFormatImporter`（形の全体は [02_規約.md](../基盤/02_規約.md) §3.4） | 11-22 | 決定記録 |
| D-ENG-61 | D-ENG-59 の YAML の細部を Unity と同じにする。値は、色が `{r: , g: , b: , a: }`、ベクトルが `{x: , y: , z: }`、bool が 0 / 1、enum が整数。オーバーライドのパラメータは `m_OverrideState` と `m_Value`（D-ENG-59 (C) の例外）。Profile の `components` には `m_` を付けない。114 のドキュメントの最上位の鍵は `MonoBehaviour:`。オーバーライドの fileID の hash64 の入力は型名の UTF-8 だけ（全体は [02_規約.md](../基盤/02_規約.md) §3.4） | 11-22 | 決定記録 |
| D-ENG-62（該当部分） | enum の整数は宣言の順に 0 から振り、振り直さない。Curve は Unity の AnimationCurve の形（`m_Curve`、`m_PreInfinity`、`m_PostInfinity`。weighted は持たない）。float は読み戻すと同じ値になる最短の 10 進表記（全体は [02_規約.md](../基盤/02_規約.md) §3.4） | 11-22 | 決定記録 |
| D-TST-05 | `test_volume_blend`: Global と Local の重なり、priority、blendDistance（本文は [40_検証.md](../品質/40_検証.md)） | 11-18 | 03 §15 |
| U-02 | FR-HIE-03（Volume の作成メニューを含む）、FR-SV-02、FR-PRJ-03〜05、FR-ECS-04 は、Volume のコアと Inspector のあとに作る。範囲は狭めず、要件を丸ごと移す（D-PH-08）。FR-INS-04 は Volume に依存しないので「エディタの土台」のまま（これらの本文は各仕様書） | 11-20 | 未確認事項 U-02、03 D-PH-08 |

## 4. 他の仕様書への依存

- [02_規約.md](../基盤/02_規約.md): コンポーネント名、オーバーライド名、パラメータ名は Unity と同じ（D-CNV-06）。
- [11_RenderGraph.md](11_RenderGraph.md): 効果が 0 のパスを飛ばす（FR-VOL-04）。
- [12_描画.md](12_描画.md)、[14_ポストプロセス.md](14_ポストプロセス.md)、[15_SurfaceCacheGI.md](15_SurfaceCacheGI.md): VolumeStack から値を読む側。Add Override のカテゴリ（Post-processing / Lighting / Sky / Exposure）に入るオーバーライドの定義は、各仕様書が持つ。
- [20_ECS.md](../基盤/20_ECS.md): `Volume` は ECS のコンポーネント。型情報の登録と、描画用データの取り出し（FR-ECS-04）は Volume のコアと Inspector のあとに作る（U-02）。
- [21_通信と同期.md](../エディタ/21_通信と同期.md)、[25_Inspector.md](../エディタ/25_Inspector.md): Profile の編集と同期、Volume の Inspector（FR-INS-06）、カーブエディタ（FR-INS-10）。
- [24_Hierarchy.md](../エディタ/24_Hierarchy.md): Volume（Global / Box / Sphere）の作成（FR-HIE-03。Volume のコアと Inspector のあとに作る。U-02）。
- [26_Project.md](../エディタ/26_Project.md): Volume Profile の新規作成（FR-PRJ-04）、GUID と `.meta`（FR-PRJ-05）。
- [29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md): Volume パネル（FR-DBG-06）。
- [40_検証.md](../品質/40_検証.md): CPU テスト、許容値、`test_volume_blend`。

## 5. 未確定事項

未確定の項目は無い（2026-11-21 にすべて決め、未確定事項のファイルを消した）。
