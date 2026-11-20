# 30 Lighting ウィンドウと Game View

| 項目 | 内容 |
|---|---|
| 対象 | Lighting ウィンドウ（FR-LGT-01〜03）、Game View（FR-GV-01） |
| 状態 | 確定（2026-11-21 に、[未確定事項](../../未確定事項/エディタ/30_LightingとGameView.md)をすべて決めた） |
| 版 | v0.2（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映） |
| 作成日 | 2026-11-20 |
| 出典 | 草案 01 §17（FR-LGT、FR-GV）、02 S-12、S-13、03（D-GI-09、D-GI-10、D-SCOPE-04 ほか）、04 と 06 §3.3（Q-VP-04、Q-VP-05、Q-DBG-05）、未確認事項 U-01、U-03、U-09。優先順位は 03 > 06 > 01 > 02 > 00。2026-11-21 に、利用者が未確定事項の推奨（notes B の案を含む）を採用した（D-PH-10）。採用した中身は 3.4 節 |

## 1. 目的と範囲

### 作る

- Lighting ウィンドウ: Environment（Sky の種類（Physically Based Sky だけ）、Sun Source、Environment Intensity、Reflection Intensity）、Realtime GI（Surface Cache の状態と統計）、Active Override（ブレンド後の SCGI の値と、どの Volume から来たか）。
- Game View: メインカメラ（Tag が MainCamera のカメラ）の出力（ポストプロセス込み）、アスペクトと解像度の指定、Stats。

### 作らない

- ベイクの機能（D-GI-10。Lighting ウィンドウは「ベイクの機能は持たない」）。
- Cubemap と Color の空（S-13 の Sky の選択肢にあるもの）。空は Physically Based Sky だけ（2026-11-21、利用者の決定）。
- Lighting ウィンドウへの GI のデバッグ表示の配置（Rendering Debugger の GI パネルにまとめる。D-GI-09）。Lighting ウィンドウには状態と統計だけを置く。
- 時間の一時停止とコマ送り（FR-TIME-01）は、01 では同じ節にあるが、[17_アニメーションと時刻](../キャラクター/17_アニメーションと時刻.md) で扱う。

### 先に要る機能

Game View は、ポストプロセス込みの出力を出すので、PP パイプラインの骨格と基本トーンマップ（FR-PP-01）のあとに作る。Lighting ウィンドウは、Surface Cache の状態と SCGI の値を出すので、Surface Cache GI（SCGI のキャッシュ本体 FR-GI-03、SCGI オーバーライドの項目 FR-GI-05）のあとに作る。作る順番は[実装計画](../../実装計画.md)に書く。

## 2. 要件

優先度は、D-SCOPE-14 により、すべて必須。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Lighting ウィンドウの Environment | Lighting ウィンドウの Environment: Sky の種類（Physically Based Sky だけ）、Sun Source、Environment Intensity、Reflection Intensity | 必須 | UI 自動化（FlaUI）: S-13 の Environment の要素（Sky、Sun Source、Environment Intensity、Reflection Intensity）の存在、並び、名前（画素は判定しない）。ViewModel テスト: 値を変えて保存し、読み込み直して一致する | 01 §17、S-13、未確定事項 N-30-01、N-30-02 の推奨（2026-11-21、利用者の決定） | FR-LGT-01 |
| Realtime GI の状態パネル | Realtime GI（Surface Cache）: Renderer Feature の状態、Hash Occupancy、パッチ数、パスの時間、Reset Cache、Rendering Debugger を開くボタン | 必須 | 表示の値が Rendering Debugger と一致する（値の取得と一致は ViewModel テスト。UI 自動化は要素の存在だけを見る） | 01 §17、D-GI-09、S-13、未確定事項 N-30-03 の推奨（2026-11-21、利用者の決定） | FR-LGT-02 |
| Active Override の表示 | Active Override: ブレンド後の SCGI の値と、どの Volume から来たか。Inspector で編集するボタン。ベイクの機能は持たない | 必須 | 表示の値が VolumeStack と一致する（値の取得と一致は ViewModel テスト。UI 自動化は要素の存在だけを見る） | 01 §17、D-GI-05、D-GI-10、S-13、未確定事項 N-30-03 の推奨（2026-11-21、利用者の決定） | FR-LGT-03 |
| Game View | Game View: メインカメラ（Tag が MainCamera のカメラ。[25_Inspector.md](25_Inspector.md) 3.4 節）の出力（ポストプロセス込み）、アスペクトと解像度の指定、Stats。Camera 欄は、メインカメラの名前を出すだけで、選べない | 必須 | 画像テスト（D-TST-04 の画像テスト行） | 01 §17、Q-VP-04、S-12、未確定事項 K-30-01 の推奨（2026-11-21、利用者の決定） | FR-GV-01 |

注:

- 画像テストの正解は、すべて作り終えたあとに、利用者がまとめて承認する（D-PH-09）。承認までは「候補との差」で判定する（U-03-4）。
- 画像テストの許容値は D-TST-04（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255。決定的なパス、同じマシン）。
- FR-LGT-02、03 の「表示の値が一致する」は、値の取得と一致を ViewModel テストで確かめ、UI 自動化（FlaUI。U-03-6）は要素の存在だけを見る（2026-11-21、利用者の決定）。
- Lighting ウィンドウの Environment（FR-LGT-01）は、大気散乱の空と環境光（FR-RND-05）のあとに作る。Environment の項目は、空と環境光、Time Of Day で使う。FR-LGT-02、03 は、Surface Cache GI のあとに作る。Surface Cache の中身は [15_SurfaceCacheGI](../描画/15_SurfaceCacheGI.md)。

## 3. 決定事項

### 3.1 03 の決定

| ID | 決定 | 理由・根拠 | 日付 | 出典 |
|---|---|---|---|---|
| D-SCOPE-04 | Unity 風のエディタを作る（Hierarchy / Inspector / Scene / Game / Project / Console / Lighting / Rendering Debugger）。UI は WPF（D-EDT-01） | 目標 | 11-18（WPF は 11-19） | 03 §2 |
| D-GI-05 | オーバーライドの項目名は Unity と同じ（State / Intensity / Quality / Size / Distance Fallback / Sample Count / Warm-up Sample Multiplier / Temporal Smoothing）。拡張として Patch Budget を持つ。RenderFeature は ON / OFF だけで設定を持たない | Unity と同じ | 11-18 | 03 §10 |
| D-GI-09 | GI のデバッグ表示は Rendering Debugger の GI パネルにまとめる。Lighting ウィンドウには状態と統計だけを置く | デバッグ表示の置き場所を 1 つにする | 11-19 | 03 §10 |
| D-GI-10 | 透明物には適用しない。ベイク GI は持たない | Unity SCGI と同じ | 11-18 | 03 §10 |
| D-EDT-06 | 3D ビューは、ランタイムが描いた絵をエディタの Scene View / Game View の中に出す。出し方（ランタイムのウィンドウを埋め込むか、共有テクスチャか）は Q-VP-07。どちらでも WPF の部品は上に重ねられないので、ギズモ・グリッド・Stats・アイコンはランタイム側で描く | WPF の制約（airspace） | 11-19（同日に更新） | 03 §12 |
| D-ENG-08 | Dear ImGui 1.93（docking ブランチ）と ImGuizmo は、エンジン側でビューポートの中だけに使う（ギズモ、Stats、アイコンなど） | エディタ本体は WPF にしたため（D-EDT-06） | 11-19 | 03 §4 |
| D-RND-06（該当部分） | 空と環境光: Hillaire 2020 の大気散乱。太陽が動いたときだけ環境キューブを作り直し、鏡面プリフィルタと SH9 を作る。Reflection Probe は Box Projection | | 11-18 | 03 §6 |
| D-TST-04（画像テスト行） | 画像テスト（決定的なパス、同じマシン）: 平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 | | 11-18 | 03 §15 |
| D-SCOPE-14 | 完成の定義は、01 の §2〜§18、§21、§22 の全範囲。（U-09 により、NFR を含め、任意・ストレッチ項目を除く） | | 11-20 | 03 §2、U-09 |

### 3.2 04 の決定（06 §3.3、§3.2）

| ID | 決定 | 出典 |
|---|---|---|
| Q-VP-04 | Scene View と Game View の 2 つのビュー: ビューごとにスワップチェーンを 1 つ持ち、同じフレームで両方描く（06 §3.3 では「Scene / Game は別々のスワップチェーン」） | 04、06 §3.3 |
| Q-VP-05 | ツールバーはビューの外（WPF）。ビューの中はギズモ、Stats、アイコンだけ | 04、06 §3.2 |
| Q-DBG-05 | SCGI オーバーライドの拡張項目 Debug View は、Rendering Debugger に一本化する。Lighting ウィンドウには置かない | 04、06 §3.3 |

### 3.3 利用者の確認（未確認事項）

| ID | 決定 | 出典 |
|---|---|---|
| U-01 | 「PBR ライティングと影」と「空、時刻、SH9」を分け、作る順は「PBR ライティングと影」→「セルルック、スキニング、アニメーション」→「空、時刻、SH9」。作る順番は[実装計画](../../実装計画.md)に書く（D-PH-08）。この仕様書の項目（Game View、Lighting ウィンドウ）への直接の影響は、読んだ範囲では無い | 未確認事項 U-01、03 D-PH-08 |
| U-03（1、4、6） | 目視は数値の条件に替え、替えられないものだけ L3 に残す。golden は、機能のまとまりが 1 つ動いたときにまとめて承認する。UI 自動化を導入する（2026-11-21: 道具は FlaUI。範囲は部品の有無、名前、並び、有効・無効、パネル内の操作。置き場は `Tests/Editor.UiTests/`（L2）。未確定事項 P-40-01 の推奨。利用者の決定）。承認の時期は、D-PH-09 で「すべて作り終えたあとにまとめて行う」に変わった | 未確認事項 U-03、03 D-PH-09 |
| U-09 | NFR を完成の定義に含める。任意・ストレッチ項目は完成の定義から外す | 未確認事項 U-09 |

### 3.4 2026-11-21 に決めたこと（未確定事項の推奨。利用者の決定。D-PH-10）

| 項目 | 決定 | 出典 |
|---|---|---|
| 「S-13 と同じ見た目」の判定 | UI 自動化で、S-13 の要素（Sky、Sun Source、Environment Intensity、Reflection Intensity）の存在、並び、名前を確かめる。編集の往復は ViewModel テスト。画素は判定しない | 未確定事項 N-30-01 の推奨。2026-11-21、利用者の決定 |
| 空の種類 | Physically Based Sky だけ。S-13 の Cubemap と Color は作らない（01、FR-RND-05、D-RND-06 は大気散乱だけ） | 未確定事項 N-30-02 の推奨。2026-11-21、利用者の決定 |
| 値の一致の判定（FR-LGT-02、03） | 値の取得と一致を ViewModel テストで確かめ、UI 自動化は要素の存在だけを見る | 未確定事項 N-30-03 の推奨。2026-11-21、利用者の決定 |
| Game View のカメラ | 01 を正とする（U-06 の 01 > 02）。Game View は、メインカメラ（Tag が MainCamera のカメラ）の出力を出す。S-12 の Camera 欄は、メインカメラの名前を出すだけで、選べない | 未確定事項 K-30-01 の推奨。2026-11-21、利用者の決定 |

## 4. 画面

02 の S-12、S-13 をそのまま写す。

### S-12 Game View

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

- メインカメラの出力を、ポストプロセス込みで出す。Camera、Aspect、Res（解像度）、Stats（FR-GV-01）。Camera 欄はメインカメラの名前を出すだけで、選べない（3.4 節。図は 02 のまま）。
- Game View は最終の見た目を確かめる画面として使う。再生中（FR-TIME-02）の動きもここで見られる。
- 再生中で、Game View にフォーカスがあるときは、キーでモーションを替え、右ドラッグとホイールでカメラを動かせる（D-PLAY-01、D-PLAY-02。[31_再生中の入力とカメラ](31_再生中の入力とカメラ.md)）。02 の S-12 には、この操作は描かれていない。

### S-13 Lighting ウィンドウ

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

- Environment: Sky の種類、Sun Source、Environment Intensity、Reflection Intensity。Sky は Physically Based Sky だけ（02 の図の選択肢の Cubemap と Color は作らない。3.4 節）。
- Realtime GI: Surface Cache の状態と統計。デバッグ表示は Rendering Debugger の GI パネルにまとめたので、ここには置かない（D-GI-09）。
- Active Override: ブレンド後の SCGI の値と、どの Volume から来たか。Edit in Inspector でその Volume を選ぶ。
- ベイクの機能は持たない（D-GI-10）。

## 5. 他の仕様書への依存

- [12_描画](../描画/12_描画.md): 空（Physically Based Sky）、環境光、Environment Intensity / Reflection Intensity の意味。
- [13_Volume](../描画/13_Volume.md): VolumeStack、ブレンド後の値、「どの Volume から来たか」（FR-LGT-03）。
- [14_ポストプロセス](../描画/14_ポストプロセス.md): Game View はポストプロセスとトーンマップを適用した出力（FR-GV-01）。
- [15_SurfaceCacheGI](../描画/15_SurfaceCacheGI.md): Surface Cache の状態と統計（Hash Occupancy、パッチ数、パスの時間、Reset Cache）。
- [17_アニメーションと時刻](../キャラクター/17_アニメーションと時刻.md): Sun Source（Time Of Day が向きを変える Directional Light）、再生（Game View で動きを見る）。
- [22_エディタ共通](22_エディタ共通.md): ウィンドウ、ドッキング。
- [31_再生中の入力とカメラ](31_再生中の入力とカメラ.md): 再生中で、Game View にフォーカスがあるときのキーとマウスの入力、再生中のカメラ（FR-PLAY-01〜03）。
- [23_SceneView](23_SceneView.md): ビューの埋め込み方式（Q-VP-07）、スワップチェーン、Stats の描画。
- [25_Inspector](25_Inspector.md): 「Edit in Inspector」で選ぶ Volume の Inspector。
- [29_RenderingDebugger](29_RenderingDebugger.md): FR-LGT-02 の「Rendering Debugger を開くボタン」、表示の値の一致。
- [40_検証](../品質/40_検証.md): 画像テスト、golden の承認。

## 6. 未確定事項

[未確定事項/30_LightingとGameView.md](../../未確定事項/エディタ/30_LightingとGameView.md)
