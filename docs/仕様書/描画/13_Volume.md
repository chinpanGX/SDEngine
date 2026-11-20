# 13 Volume フレームワーク

| 項目 | 内容 |
|---|---|
| 対象 | Unity の Global / Local Volume を再現する Volume フレームワーク（`Volume`、`VolumeProfile`、`VolumeComponent`、`VolumeParameter<T>`、`VolumeManager`、`VolumeStack`）、ブレンド、Profile の保存 |
| 状態 | 一部未確定（[未確定事項](../../未確定事項/描画/13_Volume.md)） |
| 版 | v0.1（2026-11-20: マイルストーンの表記をなくした） |
| 作成日 | 2026-11-20 |
| 出典 | [01_requirements.md](../../草案/01_requirements.md) §5（FR-VOL-01〜04）、[03_decisions.md](../../草案/03_decisions.md) §8（D-VOL-01〜10）・D-SCOPE-02・D-SCOPE-13・D-PH-04・D-TST-04、[04_open_issues.md](../../草案/04_open_issues.md) Q-PLC-04（決定済み → 06 §3.2）、[未確認事項.md](../../草案/未確認事項.md) U-02 |

優先順位は 03 > 06 > 01 > 02 > 00（U-06）。この仕様書は、利用者が確定した内容だけを書く。

## 1. 目的と範囲

### 作る

- Unity の Global / Local Volume を、同じクラス名・同じブレンド式で再現し、ポストプロセスなどを Volume で付け替えられるようにする（D-SCOPE-02）
- パラメータ型一式（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve）
- `Volume` コンポーネント（Global / Local、Box / Sphere）、Default Profile、Profile の JSON 保存と読み込み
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
- Volume のコア（FR-VOL-01）と Inspector（FR-VOL-02、FR-INS-06）は、「PBR ライティングと影」より前に作る（D-PH-04。変更しない）。作る順番は [実装計画](../../実装計画.md)。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Volume のコア | Volume のコア: パラメータ型一式（D-VOL-02）、VolumeComponent の自己登録、VolumeProfile、VolumeManager と VolumeStack、ブレンド（D-VOL-03）、Default Profile、`Volume` コンポーネント（Global / Local、Box / Sphere） | 必須 | 確定: CPU テスト: Global と Local の重なり、priority、weight、blendDistance、override の有無（誤差 ≤ 1e-5） | 01 §5、D-VOL-01〜06 | FR-VOL-01 |
| Volume Profile の保存と読み込み | Profile の保存と読み込み（JSON、D-VOL-07） | 必須 | 確定: 編集 → 保存 → 読み込みの往復で差分がない（完全一致。D-TST-04） | 01 §5、D-VOL-07 | FR-VOL-02 |
| テスト用ダミーオーバーライド | テスト用のダミーオーバーライド 2 種 | 必須 | 確定: 編集と保存ができる（保存の往復は完全一致）。**未確定:** 「Add Override に出て」の判定手段と、ダミー 2 種の中身（[X-13-04](../../未確定事項/描画/13_Volume.md)） | 01 §5、D-VOL-10 | FR-VOL-03 |
| 無効な効果のパス省略 | 効果が 0 のコンポーネント（`IsActive()` が false）は、そのパスごと飛ばす | 必須 | 確定: 該当パスが RenderGraph に入らないことを確かめる | 01 §5、D-VOL-08 | FR-VOL-04 |

Volume の Inspector は FR-INS-06（[25_Inspector.md](../エディタ/25_Inspector.md)）、Volume のデバッグ表示は FR-DBG-06（[29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)）、Local Volume の形状とブレンド距離のギズモは FR-SV-07（[23_SceneView.md](../エディタ/23_SceneView.md)）、Volume の作成メニューは FR-HIE-03（[24_Hierarchy.md](../エディタ/24_Hierarchy.md)）。

## 3. 決定事項

### 3.1 Volume フレームワーク（D-VOL。03 §8）

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-VOL-01 | クラス名は Unity と同じ: `Volume` / `VolumeProfile` / `VolumeComponent` / `VolumeParameter<T>` / `VolumeManager` / `VolumeStack` | | 11-18 |
| D-VOL-02 | パラメータ型: Float、ClampedFloat（スライダー）、MinFloat（下限付き）、Color（HDR とアルファの指定）、Bool、Enum、Texture、Curve | | 11-18 |
| D-VOL-03 | ブレンドは Unity と同じ式（下のコード） | | 11-18 |
| D-VOL-04 | 補間: float と Color は lerp。bool、enum、texture は t > 0 のとき置き換える | | 11-18 |
| D-VOL-05 | `Volume` コンポーネント: Mode（Global / Local）、Blend Distance（Local のみ）、Weight（0〜1）、Priority、Profile。Local の形状は Box / Sphere（本家の Collider の代わり） | | 11-18 |
| D-VOL-06 | Default Profile（Unity 6 の Default Volume Profile 相当）を持つ | | 11-18 |
| D-VOL-07 | Profile は JSON のアセット（下の例）。共有アセットなので、変更は同じ Profile を使う別シーンにも反映される | Unity と同じ | 11-18 |
| D-VOL-08 | 効果が 0 のコンポーネント（`IsActive()` が false）はパスごと飛ばす | | 11-18 |
| D-VOL-09 | Volume の Inspector は 02_wireframes.md の S-02 の通り。⋮ メニューは Reset と Remove だけで、Copy / Paste Settings は作らない（D-SCOPE-13） | 機能の振り分け（D-EDT-11）に合わせる | 11-19 |
| D-VOL-10 | Add Override のカテゴリは Post-processing / Lighting / Sky / Exposure。追加済みの型は灰色にする | | 11-18 |
| D-VOL-11 | GUID と .meta（FR-PRJ-05）ができるまで、Volume は Profile をファイルのパスで指す。FR-PRJ-05 ができたら GUID で指すように替え、パスで保存したシーンは読み込むときに GUID に直す | 「Volume の Inspector」（FR-INS-06）は GUID より前に作るため。利用者の決定 | 11-21 |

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

Profile の例（D-VOL-07）:

```json
{
  "type": "VolumeProfile",
  "guid": "6f1c2a9e-...",
  "components": [
    { "type": "Tonemapping", "active": true,
      "params": { "mode": { "override": true, "value": "ACES2" } } },
    { "type": "Vignette", "active": true,
      "params": {
        "color":      { "override": false, "value": [0, 0, 0, 1] },
        "center":     { "override": false, "value": [0.5, 0.5] },
        "intensity":  { "override": true,  "value": 0.1 },
        "smoothness": { "override": true,  "value": 0.25 },
        "rounded":    { "override": false, "value": false } } }
  ]
}
```

この JSON は例（D-VOL-07 の「下の例」）。ファイルの細目（拡張子、`guid` の置き場所、enum と Color の表記）が確定かどうかは [X-13-05](../../未確定事項/描画/13_Volume.md)。

### 3.2 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-SCOPE-02 | Unity の Global / Local Volume を同じクラス名・同じブレンド式で再現し、ポストプロセスなどを Volume で付け替えられるようにする。Unity で作った設定値の感覚をそのまま使える | 11-18 | 03 §2 |
| D-PH-04 | Volume のコアと Inspector は「PBR ライティングと影」より前に作る。早く見た目に到達するため。変更しない（2026-11-20 に確認） | 11-18 | 03 §14、未確認事項「確認済み」 |
| Q-PLC-04 | Tag と Layer の扱い: Layer は Volume の LayerMask に使う。一覧は固定の既定値にする（Project Settings は作らない。D-SCOPE-13）。推奨案の採用（06 §3.2）。「エディタの土台」の Inspector と、Volume のコア（FR-VOL-01）がこれを使う | 11-20 | 04 §4、06 §3.2 |
| D-DBG-05 | Volume パネルは、各 Volume の重みとブレンド後の値を示す（本文は [29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)） | 11-19 | 03 §13 |
| D-ENG-10 | Scene と Profile は JSON。ファイル監視で Profile をホットリロードする（本文は [10_RHI.md](10_RHI.md)、[26_Project.md](../エディタ/26_Project.md)） | 11-18 | 03 §4 |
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

[未確定事項/13_Volume.md](../../未確定事項/描画/13_Volume.md)
