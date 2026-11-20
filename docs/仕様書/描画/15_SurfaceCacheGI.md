# 15 Surface Cache GI

| 項目 | 内容 |
|---|---|
| 対象 | Surface Cache GI（SCGI）、DXR の基盤、リファレンス・パストレーサ（FR-GI-01〜08、D-GI-01〜10） |
| 状態 | 確定（[未確定事項](../../未確定事項/描画/15_SurfaceCacheGI.md) の項目は、2026-11-21 にすべて決めた） |
| 版 | v0.1（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映） |
| 作成日 | 2026-11-20 |
| 出典 | 草案 01 §7（FR-GI）、03 §10（D-GI）、06 §3.3、未確認事項 U-03、U-09、03 §15（D-TST-04、D-TST-05）。優先順位は 03 > 06 > 01 > 02 > 00 |

## 1. 目的と範囲

### 作る

- DXR 1.1 の基盤（BLAS / TLAS の構築と更新、ジオメトリとマテリアルの bindless 参照、`RayQuery` による影）。
- リファレンス・パストレーサ（プログレッシブ。間接拡散だけを出すモード付き）。SCGI の正解を作るために、SCGI より先に作る（D-GI-07）。
- SCGI v1（キャッシュ本体）、v2（画面への Resolve と合成）、v3（Async Compute。SER は任意項目のため [任意/描画.md](../任意/描画.md) に移した）。
- Surface Cache Global Illumination の Volume オーバーライドと、RenderFeature。
- スキニングしたメッシュの BLAS 更新（FR-GI-06）。

### 作らない

- 透明物への GI の適用。ベイク GI（D-GI-10）。
- Lighting ウィンドウ側のデバッグ表示（Rendering Debugger の GI パネルに一本化。D-GI-09、Q-DBG-05）。
- ストレッチ項目（FR-GI-08）と SER は、任意項目のため [任意/描画.md](../任意/描画.md) に移した。

## 2. 要件

「必須」は D-SCOPE-14 と U-09（NFR を含め、任意・ストレッチ項目を除く）による。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| DXR 基盤とレイクエリ影 | DXR 基盤: BLAS / TLAS の構築と更新、ジオメトリとマテリアルの bindless 参照、RayQuery による影 | 必須 | (1) 遮蔽物が既知のシーンで、RT の影のマスクと、CPU の総当たりのレイキャストの結果の不一致の画素が 0.1% 以下（同じ幾何を厳密に解くので値を絞れる。D-TST-04 に行を足す）。(2) 01 の「RT の影とシャドウマップの影の差が許容値内」は、暫定値（案）「マスクの不一致が 1% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)。シャドウマップの解像度とバイアスで変わる） | 01 §7、未確定事項 N-15-01 の推奨（2026-11-21、利用者の決定） | FR-GI-01 |
| リファレンス・パストレーサ | リファレンス・パストレーサ（プログレッシブ、間接拡散だけを出すモード付き） | 必須 | (1) Cornell Box と Sponza の 4096 spp の正解画像（間接拡散のみ。D-GI-07）を「候補」として保存する（承認は、すべて作り終えたあとにまとめて行う。U-03-4、D-PH-09）。(2) パストレーサ自身の正しさ: furnace（一様に光る閉じた球の内側に、アルベド 1 の物体を置く）で、無限バウンスで描いた放射輝度が、光源（球の内面）の輝度と ±2%（D-TST-04 のホワイトファーネスと同じ値）。(3) 無限に広い平面が一様な空から受ける放射照度は、暫定値（案）「式の値と ±1%」で進める。(4) 乱数の種を変えた 4096 spp の 2 枚の相対平均差は、暫定値（案）「≤ 1%」で進める。(3)(4) は、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)。4096 spp のノイズの大きさは測らないと分からない） | 01 §7、D-GI-07、未確定事項 N-15-02 の推奨（2026-11-21、利用者の決定） | FR-GI-02 |
| SCGI のキャッシュ本体 | SCGI v1: キャッシュ本体（キーとハッシュ、Allocate / Schedule / Trace / Evict、無限バウンス、Distance Fallback）、Surface Cache Global Illumination オーバーライド、RenderFeature | 必須 | (1) CPU テスト: キーとハッシュ（D-GI-06 の共通ヘッダを C++ でコンパイルして確かめる）。(2) 読み戻しテスト: Cornell Box で、赤い壁の近くの床パッチの R/G ≥ 1.2（D-TST-04） | 01 §7、D-GI-06、D-GI-07、D-TST-04 | FR-GI-03 |
| SCGI の Resolve とライティング合成 | SCGI v2: Resolve（補間、À-Trous、時間累積、アップサンプル）、ライティングへの合成、Quality プリセット | 必須 | (1) パストレーサ（Cornell Box、間接拡散のみ、収束後）との相対平均誤差 ≤ 15%。(2) 静止カメラ 60 フレームで、画素ごとの標準偏差の平均（相対）≤ 2%（いずれも D-TST-04）。(3) Quality プリセットごとに、パラメータが §3.5 の表の値になることを CPU テストで確かめる。(4) ライティングへの合成は、GI だけを有効にした画像と、パストレーサの間接拡散のみの画像の相対平均誤差 ≤ 15%（D-TST-04 の SCGI の行を使う） | 01 §7、D-TST-04、未確定事項 N-15-03 の推奨（2026-11-21、利用者の決定） | FR-GI-04 |
| SCGI オーバーライドの項目 | オーバーライドの項目: State、Intensity、Quality、Size、Distance Fallback、Sample Count、Warm-up Sample Multiplier、Temporal Smoothing、拡張として Patch Budget | 必須 | ブレンドは D-TST-04 の「Volume のブレンド（CPU）: 期待値との差 ≤ 1e-5」を使う（D-GI-05 のとおり GI オーバーライドは Volume のオーバーライドの 1 つなので、D-VOL-03 の式でブレンドされる）。Inspector に出ることは、(a) Reflection の出力に 9 項目（D-GI-05 の 8 項目 ＋ Patch Budget）の名前がそろう（集合の一致）、(b) Inspector の ViewModel に 9 項目が並ぶ（ViewModel テスト）、で判定する。画面に出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。画素は比べない）で確かめる | 01 §7、D-GI-05、D-VOL-03、D-TST-04、未確定事項 N-15-04 の推奨（2026-11-21、利用者の決定）。UI 自動化の道具は FlaUI | FR-GI-05 |
| スキニングメッシュの BLAS 更新 | スキニングしたメッシュの BLAS を、ポーズが変わったときに更新する | 必須 | (1) ポーズを変えたとき、BLAS の更新回数がちょうど 1 増え、ポーズが同じなら増えない（決定的な値）。(2) 01 の「ポーズを変えたあと、RT の影が新しいポーズに追従する」は、暫定値（案）「変えたポーズの CPU のメッシュに対するレイキャストの影のマスクと、RT の影のマスクの不一致が 1% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)。スキニングの GPU と CPU の差の大きさは測らないと分からない） | 01 §7、D-TOON-08、未確定事項 N-15-05 の推奨（2026-11-21、利用者の決定） | FR-GI-06 |
| GI の Async Compute 実行 | Async Compute（SER の部分は [任意/描画.md](../任意/描画.md) の FR-GI-07-SER） | 必須 | 01 の「PIX で前後を記録する」は、自前の計測での判定に替える（U-03-3）。Async Compute へのパス振り分け（FR-RG-08。[11_RenderGraph](11_RenderGraph.md)）と同じテストで判定する（画像の一致、キューが Compute、2 つのキューの区間の重なり、フレーム時間の暫定値） | 01 §7、U-03、U-09、D-ENG-04、D-RG-07、未確定事項 N-15-06 の推奨（2026-11-21、利用者の決定） | FR-GI-07 |

FR-GI-08: 任意項目のため [任意/描画.md](../任意/描画.md) に移した。

注:

- 01 の FR-GI-07 の受け入れ条件は、U-09 と U-03 の決定がまだ反映されていない（未確認事項 U-09 の「反映が要る箇所」）。この仕様書は決定の側に合わせて書いた。
- NFR-07（`test_sponza`・1080p・その時点で有効な機能を全部入れた状態で GPU フレーム時間の平均 ≤ 16.6 ms）は、GI を入れた状態にも適用される（U-03-2、U-09）。60 fps が GI まで守れるかは、未測定（U-03）。判定は [41_非機能](../品質/41_非機能.md) に従う。パスごとの予算は、[実装で確定すること](../実装で確定すること.md) の §2.3 の 15 と §3 で扱う。

## 3. 決定事項

### 3.1 Surface Cache GI（03 §10）

| ID | 決定 | 理由・根拠 | 日付 | 出典 |
|---|---|---|---|---|
| D-GI-01 | 方式: カメラに追従するクリップマップ上の「パッチ」（セル × 法線方向 8 方向）をハッシュで管理し、DXR 1.1 の `RayQuery`（compute）でトレースする | 実装量が中程度で、Unity SCGI と同じ操作感（Size / Sample Count / Temporal Smoothing）にできる。Lumen のカード方式はストレッチ | 11-18 | 03 §10 |
| D-GI-02 | データ: 64bit キー、`PatchEntry` は 40 bytes、容量は 2^18（既定）〜 2^20。オープンアドレス法。64bit アトミックが使えない GPU では 32bit キー 2 本で代替 | | 11-18 | 03 §10 |
| D-GI-03 | クリップマップの例: Size 64 m、4 段、セル 0.25 / 0.5 / 1 / 2 m | | 11-18 | 03 §10 |
| D-GI-04 | 処理: Allocate → Schedule → Trace → Evict → Resolve → ライティングで合成。推定は E ≈ π × ΣL / N、蓄積は α = max(1 / (n + 1), 1 − TemporalSmoothing) の EMA | | 11-18 | 03 §10 |
| D-GI-05 | オーバーライドの項目名は Unity と同じ（State / Intensity / Quality / Size / Distance Fallback / Sample Count / Warm-up Sample Multiplier / Temporal Smoothing）。拡張として Patch Budget を持つ。RenderFeature は ON / OFF だけで設定を持たない | Unity と同じ | 11-18 | 03 §10 |
| D-GI-06 | キーとハッシュ関数は `.hlsli` と C++ の両方でコンパイルできる共通ヘッダに置く | CPU テストできるようにする | 11-18 | 03 §10 |
| D-GI-07 | 検証: 先にリファレンス・パストレーサを作り、Cornell Box と Sponza の正解画像（間接拡散のみ）を用意する。Cornell Box の読み戻しテストで色の回り込みを数値で確かめる | デバッグしにくい機能なので正解を先に作る | 11-18 | 03 §10 |
| D-GI-08 | 段階: v1（キャッシュ本体）→ v2（画面への Resolve と合成）→ v3（Async Compute。SER は任意項目のため [任意/描画.md](../任意/描画.md) に移した）→ ストレッチ（任意項目のため [任意/描画.md](../任意/描画.md) に移した） | | 11-18 | 03 §10 |
| D-GI-09 | GI のデバッグ表示は Rendering Debugger の GI パネルにまとめる。Lighting ウィンドウには状態と統計だけを置く | デバッグ表示の置き場所を 1 つにする | 11-19 | 03 §10 |
| D-GI-10 | 透明物には適用しない。ベイク GI は持たない | Unity SCGI と同じ | 11-18 | 03 §10 |

### 3.2 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-SCOPE-03 | 最新機能を取り入れる: Surface Cache GI（Unity 6.7 の SCGI 相当）、ACES 2.0 / AgX / Khronos PBR Neutral と HDR 出力、URP 6.7 相当の SSR / GTAO | 11-18 | 03 §2 |
| D-SCOPE-14 | 完成の定義は、01 の §2〜§18、§21、§22 の全範囲（ポストプロセスを含む）。「画面クリアと三角形」から「仕上げ」までのすべてを作る。期間は固定しない。目的はポートフォリオ。（U-09 により、NFR（01 §19）を含め、任意・ストレッチ項目を除く。03 への追記は未実施） | 11-20 | 03 §2、U-09 |
| D-ENV-01 | 開発機は Windows 11 と DXR Tier 1.1 対応 GPU。理由: SCGI に DXR が必須 | 11-18 | 03 §3 |
| D-ENG-04 | レイトレーシングは DXR 1.1 のインライン `RayQuery`。SM 6.9 の SER は「仕上げ」で任意に試す。1.72x のプレビュー機能は追わない | 11-18 | 03 §4 |
| D-RG-07 | Async Compute（SCGI、GTAO）は「仕上げ」で RenderGraph の上で扱う | 11-18 | 03 §7 |
| D-RND-01（該当行） | パス 6「Surface Cache GI」: 入力は GBuffer と TLAS、出力は間接拡散光。URP での相当は SCGI（下の表）。RenderFeature で足したパスもグラフに入る（D-RG-05） | 11-18 | 03 §6、§7 |
| D-RND-06（該当部分） | 空と環境光: SH9 は SCGI の Distance Fallback にも使う（SH9 は空の仕事で作る。[12_描画](12_描画.md)） | 11-18 | 03 §6 |
| D-TST-04（SCGI の行） | SCGI とパストレーサ（Cornell Box、間接拡散のみ、収束後）: 相対平均誤差 ≤ 15%。SCGI の時間安定性（静止カメラ 60 フレーム）: 画素ごとの標準偏差の平均（相対）≤ 2%。SCGI の色の回り込み（CPU 読み戻し）: 赤い壁付近の床パッチの R/G ≥ 1.2。変えるときは先に 03 の表を書き換え、変更履歴に理由を残す。GPU やドライバが変わったら golden を作り直して記録する | 11-18 | 03 §15 |
| D-TST-05（該当行） | テストシーン `test_cornell_box`（GI の色の回り込み、パストレーサとの比較）、`test_sponza`（総合: 影・IBL・GI・PP） | 11-18 | 03 §15 |

パス 6（D-RND-01 の表から）:

| # | パス | 主な入力 | 主な出力 | URP での相当 / 備考 |
|---|---|---|---|---|
| 6 | Surface Cache GI | GBuffer、TLAS | 間接拡散光 | SCGI |

### 3.3 04 の決定（06 §3.3）

| ID | 決定 | 出典 |
|---|---|---|
| Q-DBG-05 | SCGI オーバーライドの拡張項目 Debug View は、Rendering Debugger に一本化する（D-GI-09 に合わせ、計画書 v0.1 §8.5 の Debug View は持たない） | 04、06 §3.3 |
| Q-DEMO-02 | 時刻が進むときの TAA と GI の追従: 1 日の長さを短くしすぎない。SCGI の Temporal Smoothing をデモ用に調整する。「TAA と画面空間エフェクト」と「Surface Cache GI」のときに行う | 04、06 §3.3 |

### 3.4 利用者の確認（未確認事項）

| ID | 決定 | 出典 |
|---|---|---|
| U-03（3） | PIX は任意に揃える。「PIX で見る」条件（FR-RG-05、07、08、FR-GI-07）は、自前の計測での判定に替える。PIX は利用者が不具合の調査で手動で使う | 未確認事項 U-03 |
| U-03（4、5） | golden の承認は、すべて作り終えたあとにまとめて行う（D-PH-09）。承認までの画像テストは「候補との差」で判定する。要件の状態は 4 つ（未着手 → 実装済み・未検証 → 検証済み → 承認済み） | 未確認事項 U-03 |
| U-09 | NFR を完成の定義に含める。任意・ストレッチ項目（PCSS、Contact Shadows、Burley 拡散、FR-GI-08 のストレッチ）は完成の定義から外す。SER は任意に揃え、FR-GI-07 の条件は「SER が使える環境でのみ」に直す。開発機（RTX 3060 Ti）で SER が使えるかは未確認 | 未確認事項 U-09 |

### 3.5 Quality プリセット（暫定値）

Quality プリセットの値は、暫定値（案）の次の表で進め、測った値と見た目を記録し、最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)。値は性能（NFR-07）との兼ね合いで測って決める）。表は DX12_Engine_Plan.md §8.5（プリセットはセル、サンプル数、容量で、High で Distance Fallback）と D-GI-02、D-GI-03 に沿う（未確定事項 N-15-03 の推奨（2026-11-21、利用者の決定））。

| Quality | 最小セル | Sample Count | 容量 | Distance Fallback |
|---|---|---|---|---|
| Low | 0.5 m | 1 | 2^18 | なし |
| Medium | 0.25 m | 2 | 2^18 | なし |
| High | 0.25 m | 4 | 2^19 | あり |
| Custom | 各値を直接設定する | | | |

## 4. 画面

この仕様書が作るエディタの画面は無い。GI に関する画面は次のとおり。

- Rendering Debugger の GI パネル（S-14。FR-DBG-11）: [29_RenderingDebugger](../エディタ/29_RenderingDebugger.md)
- Lighting ウィンドウの Realtime GI と Active Override（S-13。FR-LGT-02、03）: [30_LightingとGameView](../エディタ/30_LightingとGameView.md)
- Surface Cache Global Illumination オーバーライドの Inspector 表示（S-02 の一部）: [25_Inspector](../エディタ/25_Inspector.md)、[13_Volume](13_Volume.md)

## 5. 他の仕様書への依存

- [10_RHI](10_RHI.md): DXR（Tier 1.1）の機能確認、BLAS / TLAS のバッファ、`RayQuery` を使うコンピュート。
- [11_RenderGraph](11_RenderGraph.md): GI のパスの登録（D-RG-05）、Async Compute（D-RG-07、FR-RG-08）。
- [12_描画](12_描画.md): GBuffer、Deferred Lighting への合成、SH9（Distance Fallback）、シャドウマップ（FR-GI-01 の比較相手）。
- [13_Volume](13_Volume.md): オーバーライドの枠組みとブレンド（D-VOL-03）。
- [16_セルルックとスキニング](../キャラクター/16_セルルックとスキニング.md): スキニングしたメッシュ（FR-GI-06 の BLAS 更新の対象）。トゥーンの GI の受け方（Q-TOON-04: GI Equalization）。
- [29_RenderingDebugger](../エディタ/29_RenderingDebugger.md): FR-DBG-11（GI パネル）。
- [30_LightingとGameView](../エディタ/30_LightingとGameView.md): FR-LGT-02、03。
- [40_検証](../品質/40_検証.md): D-TST-04 の許容値、`test_cornell_box`、golden の承認。
- [41_非機能](../品質/41_非機能.md): NFR-07（16.6 ms）。
- [任意/描画.md](../任意/描画.md): 完成の定義に入らない任意項目（FR-GI-07-SER、FR-GI-08）。
- [42_デモ](../キャラクター/42_デモ.md): FR-DEMO-02（GI の間接光が時刻に追従する）。

## 6. 未確定事項

[未確定事項\15_SurfaceCacheGI.md](../../未確定事項/描画/15_SurfaceCacheGI.md)
