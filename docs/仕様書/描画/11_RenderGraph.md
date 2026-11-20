# 11 RenderGraph

| 項目 | 内容 |
|---|---|
| 対象 | RenderGraph（パスの登録、実行順とバリアの自動決定、カリング、リソースのエイリアス、パスごとの計測、Rendering Debugger への情報の受け渡し、Enhanced Barriers、Async Compute） |
| 状態 | 一部未確定（[未確定事項](../../未確定事項/描画/11_RenderGraph.md)） |
| 版 | v0.1 |
| 作成日 | 2026-11-20 |
| 出典 | [01_requirements.md](../../草案/01_requirements.md) §3（FR-RG-01〜08）、[03_decisions.md](../../草案/03_decisions.md) §7（D-RG-01〜07）、[04_open_issues.md](../../草案/04_open_issues.md) Q-DBG-01・02（決定済み → 06 §3.2）、[未確認事項.md](../../草案/未確認事項.md) U-03・U-09 |

優先順位は 03 > 06 > 01 > 02 > 00（U-06）。この仕様書は、利用者が確定した内容だけを書く。

## 1. 目的と範囲

### 作る

- Unity 6 の RenderGraph と同じ考え方の、パスの登録、コンパイル、実行の 3 段階（D-RG-01）
- 宣言から実行順とリソースバリアを自動で決める仕組み。まず従来の `ResourceBarrier`、M7 で Enhanced Barriers（D-RG-02）
- 出力に寄与しないパスのカリングと、トランジェントリソースの Placed Resource によるエイリアス（D-RG-03）
- 全パスの PIX マーカーとタイムスタンプ（D-RG-04）
- RenderFeature で足したパス（SCGI、トゥーンなど）もグラフに入ること（D-RG-05）
- グラフの情報を Rendering Debugger に渡すこと（FR-RG-06）
- Async Compute のキューへのパスの振り分け（SCGI、GTAO。M7。D-RG-07）

### 作らない

- 複数のパスを 1 つのネイティブレンダーパスにまとめる機能（タイルベースのモバイル GPU 向け）。モバイルは対象外（D-RG-06、01 §20）

## 2. 要件

読み方（共通）:

- 優先度は、利用者が「草案の全範囲が完成」と決めた（D-SCOPE-14）ので、この表の項目はすべて「必須」。
- 「画像テスト」は、D-TST-04 の画像テストの行（決定的なパス、同じマシンで、平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で判定する。比較先は、承認済みなら golden、承認前は AI が保存した「候補」（U-03-4）。
- PIX は任意（U-03-3）。PIX があるかどうかを、合否の条件にしない。PIX は、利用者が不具合の調査で手動で使う。「PIX で見る」の条件は、自前の計測での判定に替える。替える中身は未確定。
- 「Debug Layer の警告が 0」は NFR-02（毎タスク、L0）に連なる。

| 機能名 | 要件 | 優先度 | マイルストーン | 受け入れ条件 | 出典 | ID |
|---|---|---|---|---|---|---|
| Render Graph のパス登録 | パスを `AddPass(name, setup, execute)` で登録し、setup で `Read` / `Write` / `Create` を宣言する | 必須 | M1（Phase 1） | 確定: 3 パス構成の画像テストが一致する | 01 §3、D-RG-01 | FR-RG-01 |
| 実行順とバリアの自動決定 | 宣言から実行順とリソースバリアを自動で決める（まず従来の `ResourceBarrier`） | 必須 | M1（Phase 1） | 確定: Debug Layer のバリアの警告が 0 | 01 §3、D-RG-02 | FR-RG-02 |
| 不要パスのカリング | 最終出力に寄与しないパスは実行しない（カリング） | 必須 | M1（Phase 1） | 確定: 出力を使わないダミーパスが実行されないことを CPU テストで確かめる | 01 §3、D-RG-03 | FR-RG-03 |
| トランジェントリソースのメモリ共有 | トランジェントリソースを Placed Resource でエイリアスし、寿命が重ならないリソースどうしでメモリを共有する | 必須 | M1（Phase 1） | 確定: 割り当てが寿命と矛盾しないことを CPU テストで確かめる。画像テストが一致する | 01 §3、D-RG-03 | FR-RG-04 |
| パスごとの PIX マーカーとタイムスタンプ | 全パスに PIX マーカーとタイムスタンプを入れる | 必須 | M1（Phase 1） | 確定: パスごとの GPU 時間が取れる。PIX を合否の条件にしない（U-03-3）。**未確定:** 「PIX でパス名が見える」に替わる、自前の計測での判定の中身（[X-11-01](../../未確定事項/描画/11_RenderGraph.md)）。パスごとの時間の合計の判定は FR-DBG-03（[29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)。合計がフレームの GPU 時間の ±10% 以内） | 01 §3、D-RG-04、U-03 | FR-RG-05 |
| Render Graph 情報のデバッガ連携 | グラフの情報（パス、リソース、アクセスの種類、生存区間、カリングの有無、キュー）を Rendering Debugger に渡す | 必須 | M2（Phase 1） | 確定: 出力内容を CPU テストで確かめる。**未確定:** 「Render Graph Viewer（S-07）に表示される」の判定手段（[X-11-02](../../未確定事項/描画/11_RenderGraph.md)） | 01 §3、Q-DBG-02 | FR-RG-06 |
| Enhanced Barriers への切替 | Enhanced Barriers に切り替える | 必須 | M7（Phase 4） | 確定: 画像テストが一致する。**未確定:** 「PIX で前後を記録する」に替わる判定（[X-11-03](../../未確定事項/描画/11_RenderGraph.md)） | 01 §3、D-RG-02 | FR-RG-07 |
| Async Compute へのパス振り分け | Async Compute のキューにパスを振り分ける（SCGI、GTAO） | 必須 | M7（Phase 4） | 確定: 画像テストが一致する。**未確定:** 「PIX で前後を記録する」に替わる判定（[X-11-04](../../未確定事項/描画/11_RenderGraph.md)） | 01 §3、D-RG-07 | FR-RG-08 |

## 3. 決定事項

### 3.1 RenderGraph（D-RG。03 §7）

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-RG-01 | Unity 6 の RenderGraph と同じ考え方にする。パスは `AddPass(name, setup, execute)` で登録し、setup で `Read` / `Write` / `Create` を宣言する | Unity と同じく「登録 → コンパイル → 実行」の 3 段階 | 11-18 |
| D-RG-02 | 宣言から実行順とリソースバリアを自動で決める。まず従来の `ResourceBarrier`、M7 で Enhanced Barriers | DX12 ではバリアをアプリが出す必要があり、ここが一番の利点 | 11-18 |
| D-RG-03 | 最終出力に寄与しないパスはカリングする。トランジェントリソースは Placed Resource でエイリアスする | メモリを節約する | 11-18 |
| D-RG-04 | 全パスに PIX マーカーとタイムスタンプを入れる | Rendering Debugger でパスごとの GPU 時間を出す | 11-18 |
| D-RG-05 | RenderFeature で足したパス（SCGI、トゥーンなど）もグラフに入る | URP の ScriptableRendererFeature と同じ | 11-18 |
| D-RG-06 | 複数のパスを 1 つのネイティブレンダーパスにまとめる機能（タイルベースのモバイル GPU 向け）は入れない | モバイルは対象外 | 11-19 |
| D-RG-07 | Async Compute（SCGI、GTAO）は M7 で RenderGraph の上で扱う | | 11-18 |

### 3.2 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-ENG-09 | フレーム・イン・フライトは 2〜3。定数とアップロードはフレームごとのリングバッファ。コマンドの記録は当面シングルスレッドで、パス単位の並列記録は M7 以降（本文は [10_RHI.md](10_RHI.md)） | 11-18 | 03 §4 |
| D-DBG-04 | Render Graph Viewer は、Unity の Render Graph Viewer と同じく、リソースとパスを並べて読み書きの種類と生存区間を示し、カリングされたパスも表示できる（本文は [29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)） | 11-19 | 03 §13 |
| Q-DBG-02 | Render Graph の情報は、グラフの構成が変わったときと Paused にしたときに取る（統計は 4〜10 Hz）。推奨案の採用（06 §3.2） | 11-20 | 04 §3、06 §3.2 |
| Q-DBG-01 | Rendering Debugger のウィジェットに、Render Graph 用の行列表示を含む。推奨案の採用（06 §3.2） | 11-20 | 04 §3、06 §3.2 |
| FR-ECS-04（01 §21。D-ECS-03 は「（提案）」のまま） | 描画はシステムが ECS から描画用のデータ（メッシュ、マテリアル、ライト、カメラ、Volume）を取り出して RenderGraph に渡す。RenderGraph のパスは ECS を直接見ない。FR-ECS-04 は U-02 により M4-01〜02 のあとへ移る | 11-20（U-02） | 01 §21、未確認事項 U-02 |
| U-03-2 | NFR-07 は `test_sponza`・1080p・そのマイルストーンで有効な機能を全部入れた状態で、GPU フレーム時間の平均が 16.6 ms 以下。基準機は RTX 3060 Ti。RenderGraph の最適化（エイリアス、Async Compute）はこの条件の下で行う（本文は [41_非機能.md](../品質/41_非機能.md)） | 11-20 | 未確認事項 U-03 |

パスの構成そのもの（どのパスがあるか）は D-RND-01（[12_描画.md](12_描画.md)）。

## 4. 他の仕様書への依存

- [10_RHI.md](10_RHI.md): 基盤。D3D12MA、フェンス、Debug Layer。
- [12_描画.md](12_描画.md): グラフに載るパスの表（D-RND-01）。
- [15_SurfaceCacheGI.md](15_SurfaceCacheGI.md): RenderFeature としての SCGI。Async Compute の対象。
- [16_セルルックとスキニング.md](../キャラクター/16_セルルックとスキニング.md): RenderFeature としてのトゥーン。
- [20_ECS.md](../基盤/20_ECS.md): ECS から RenderGraph への受け渡し（FR-ECS-04）。
- [29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md): FR-RG-06 の出力の受け手（Render Graph Viewer）。FR-DBG-03（パスごとの GPU 時間）。
- [40_検証.md](../品質/40_検証.md): 画像テスト、golden、UI 自動化（U-03-6）の範囲。
- [41_非機能.md](../品質/41_非機能.md): NFR-02、NFR-07。

## 5. 未確定事項

[未確定事項/11_RenderGraph.md](../../未確定事項/描画/11_RenderGraph.md)
