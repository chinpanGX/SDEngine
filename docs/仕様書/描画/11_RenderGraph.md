# 11 RenderGraph

| 項目 | 内容 |
|---|---|
| 対象 | RenderGraph（パスの登録、実行順とバリアの自動決定、カリング、リソースのエイリアス、パスごとの計測、Rendering Debugger への情報の受け渡し、Enhanced Barriers、Async Compute） |
| 状態 | 一部未確定（Async Compute の性能の見直し: [未確定事項 P-11-01](../../未確定事項/描画/11_RenderGraph.md)） |
| 版 | v0.1（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映）（2026-11-22: FR-RG-07、08 を測るシーンと解像度、Async Compute に置く SCGI のパス、スナップショットの JSON の形、3 パス構成のテストシーンを書いた。D-PH-15）（2026-12-05: FR-RG-08 の測るシーンを D-RG-09 にそろえ、フレーム時間の比と重なりを合否から外した。D-RG-10） |
| 作成日 | 2026-11-20 |
| 出典 | [01_requirements.md](../../1次情報/草案/01_requirements.md) §3（FR-RG-01〜08）、[03_decisions.md](../../1次情報/草案/03_decisions.md) §7（D-RG-01〜07）、[04_open_issues.md](../../1次情報/草案/04_open_issues.md) Q-DBG-01・02（決定済み → 06 §3.2）、[未確認事項.md](../../1次情報/草案/未確認事項.md) U-03・U-09、[決定記録](../../1次情報/決定記録.md)（D-PH-15）、作業の計画の決めたこと（FR-RG-01、FR-RG-06、FR-RG-07、FR-RG-08。2026-11-22） |

優先順位は 03 > 06 > 01 > 02 > 00（U-06）。この仕様書は、利用者が確定した内容だけを書く。

## 1. 目的と範囲

### 作る

- Unity 6 の RenderGraph と同じ考え方の、パスの登録、コンパイル、実行の 3 段階（D-RG-01）
- 宣言から実行順とリソースバリアを自動で決める仕組み。まず従来の `ResourceBarrier`、「仕上げ」で Enhanced Barriers（D-RG-02）
- 出力に寄与しないパスのカリングと、トランジェントリソースの Placed Resource によるエイリアス（D-RG-03）
- 全パスの PIX マーカーとタイムスタンプ（D-RG-04）
- RenderFeature で足したパス（SCGI、トゥーンなど）もグラフに入ること（D-RG-05）
- グラフの情報を Rendering Debugger に渡すこと（FR-RG-06）
- Async Compute のキューへのパスの振り分け（SCGI、GTAO。D-RG-07）

### 作らない

- 複数のパスを 1 つのネイティブレンダーパスにまとめる機能（タイルベースのモバイル GPU 向け）。モバイルは対象外（D-RG-06、01 §20）

## 2. 要件

読み方（共通）:

- 優先度は、利用者が「草案の全範囲が完成」と決めた（D-SCOPE-14）ので、この表の項目はすべて「必須」。
- 「画像テスト」は、D-TST-04 の画像テストの行（決定的なパス、同じマシンで、平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で判定する。比較先は、承認済みなら golden、承認前は AI が保存した「候補」（U-03-4）。
- PIX は任意（U-03-3）。PIX があるかどうかを、合否の条件にしない。PIX は、利用者が不具合の調査で手動で使う。「PIX で見る」の条件は、自前の計測での判定に替える。替えた中身は、FR-RG-05、07、08 の受け入れ条件に書いた（2026-11-21、利用者の決定）。
- 「Debug Layer の警告が 0」は NFR-02（要件ごと、L0）に連なる。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Render Graph のパス登録 | パスを `AddPass(name, setup, execute)` で登録し、setup で `Read` / `Write` / `Create` を宣言する | 必須 | 確定: 3 パス構成（描く → 反転 → 出力へ写す。テストシーン `test_render_graph`）の画像テストが一致する | 01 §3、D-RG-01、作業の計画の決めたこと（FR-RG-01。D-PH-15） | FR-RG-01 |
| 実行順とバリアの自動決定 | 宣言から実行順とリソースバリアを自動で決める（まず従来の `ResourceBarrier`） | 必須 | 確定: Debug Layer のバリアの警告が 0 | 01 §3、D-RG-02 | FR-RG-02 |
| 不要パスのカリング | 最終出力に寄与しないパスは実行しない（カリング） | 必須 | 確定: 出力を使わないダミーパスが実行されないことを CPU テストで確かめる | 01 §3、D-RG-03 | FR-RG-03 |
| トランジェントリソースのメモリ共有 | トランジェントリソースを Placed Resource でエイリアスし、寿命が重ならないリソースどうしでメモリを共有する | 必須 | 確定: 割り当てが寿命と矛盾しないことを CPU テストで確かめる。画像テストが一致する | 01 §3、D-RG-03 | FR-RG-04 |
| パスごとの PIX マーカーとタイムスタンプ | 全パスに PIX マーカーとタイムスタンプを入れる | 必須 | 確定: パスごとの GPU 時間が取れる。PIX を合否の条件にしない（U-03-3）。「PIX でパス名が見える」に替えて、(a) マーカーのラッパが Begin / End の呼び出しを CPU に記録し、Begin と End の数が等しく、パス名の集合が、カリングされないパスの名前の集合と完全一致する。(b) 1 フレームのタイムスタンプを読み戻し、各パスの時間が 0 より大きく有限で、パスの数が (a) と等しい。PIX での表示は、PIX がある環境の PIX キャプチャボタン（FR-DBG-08）で補う（任意。合否に入れない）。パスごとの時間の合計の判定は FR-DBG-03（[29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)。合計がフレームの GPU 時間の ±10% 以内） | 01 §3、D-RG-04、U-03、未確定事項 X-11-01 の推奨（2026-11-21、利用者の決定） | FR-RG-05 |
| Render Graph 情報のデバッガ連携 | グラフの情報（パス、リソース、アクセスの種類、生存区間、カリングの有無、キュー）を Rendering Debugger に渡す。スナップショットの JSON は、この 6 つだけを `passes`、`resources`、`accesses` の 3 つの配列で持ち、リソースの形式や大きさは入れない（D-PH-15） | 必須 | 確定: 出力内容を CPU テストで確かめる。Render Graph Viewer（S-07）の ViewModel の行数とパス名が、Render Graph の出力と一致する（ViewModel テスト）。画面に出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。部品の有無、名前、並びを確かめ、画素は比べない）で確かめる（Render Graph Viewer FR-DBG-04 と同じテスト） | 01 §3、Q-DBG-02、未確定事項 X-11-02 の推奨（2026-11-21、利用者の決定。UI 自動化の道具は FlaUI）、作業の計画の決めたこと（FR-RG-06。D-PH-15） | FR-RG-06 |
| Enhanced Barriers への切替 | Enhanced Barriers に切り替える | 必須 | 確定: 画像テストが一致する。(a) と GPU フレーム時間は、`test_sponza`、1080p（NFR-07 と同じ条件で、その時点の全機能が入る）で測る（D-PH-15）。「PIX で前後を記録する」に替えて、(a) Enhanced Barriers 版と従来版を同じシーンで描き、画像の差が画像テストの行の範囲内（golden を使わない比較）。(b) GPU-Based Validation とバリアの警告が 0。(c) Render Graph の出力にバリアの方式と本数を残し、Enhanced 版の本数が従来版より多くない。GPU フレーム時間の平均は、暫定値（案）従来版の 105% 以下で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../実装で確定すること.md)。105% に根拠は無い） | 01 §3、D-RG-02、U-03、未確定事項 X-11-03 の推奨（2026-11-21、利用者の決定）、作業の計画の決めたこと（FR-RG-07。D-PH-15） | FR-RG-07 |
| Async Compute へのパス振り分け | Async Compute のキューにパスを振り分ける（SCGI、GTAO）。SCGI は、キャッシュの更新の Allocate、Schedule、Trace、Evict の 4 つのパスをコンピュートのキューに置き、画面に出す Resolve 以降はグラフィックスのキューに残す（重い Trace をほかのパスと重ねるため。D-PH-15） | 必須 | 確定: 画像テストが一致する。(a) とフレーム時間は、`test_cornell_box_gi` に `Tests/Scenes/gtao_and_scgi.volumeprofile` を当て、1920x1080 で測る（GTAO と SCGI の両方が Render Graph に入るシーン。D-RG-09）。「PIX で前後を記録する」に替えて、(a) Async 版と、同じパスを全部グラフィックスのキューに置いた版の画像の差が、画像テストの行の範囲内。(b) Render Graph の出力で、対象のパス（SCGI、GTAO）のキューが Compute。2 つのキューのパスの区間の重なり（`GetClockCalibration` で 2 つのキューの時計を突き合わせて測る。[実装で確定すること](../実装で確定すること.md) §2.3 の 14）と、同期版に対するフレーム時間の比は、測った値を記録し、合否に使わない（D-RG-10）。見直しは未確定（[未確定事項 P-11-01](../../未確定事項/描画/11_RenderGraph.md)） | 01 §3、D-RG-07、D-RG-09、D-RG-10、U-03、未確定事項 X-11-04 の推奨（2026-11-21、利用者の決定）、作業の計画の決めたこと（FR-RG-08。D-PH-15） | FR-RG-08 |

## 3. 決定事項

### 3.1 RenderGraph（D-RG。03 §7）

| ID | 決定 | 理由・根拠 | 日付 |
|---|---|---|---|
| D-RG-01 | Unity 6 の RenderGraph と同じ考え方にする。パスは `AddPass(name, setup, execute)` で登録し、setup で `Read` / `Write` / `Create` を宣言する | Unity と同じく「登録 → コンパイル → 実行」の 3 段階 | 11-18 |
| D-RG-02 | 宣言から実行順とリソースバリアを自動で決める。まず従来の `ResourceBarrier`、「仕上げ」で Enhanced Barriers | DX12 ではバリアをアプリが出す必要があり、ここが一番の利点 | 11-18 |
| D-RG-03 | 最終出力に寄与しないパスはカリングする。トランジェントリソースは Placed Resource でエイリアスする | メモリを節約する | 11-18 |
| D-RG-04 | 全パスに PIX マーカーとタイムスタンプを入れる | Rendering Debugger でパスごとの GPU 時間を出す | 11-18 |
| D-RG-05 | RenderFeature で足したパス（SCGI、トゥーンなど）もグラフに入る | URP の ScriptableRendererFeature と同じ | 11-18 |
| D-RG-06 | 複数のパスを 1 つのネイティブレンダーパスにまとめる機能（タイルベースのモバイル GPU 向け）は入れない | モバイルは対象外 | 11-19 |
| D-RG-07 | Async Compute（SCGI、GTAO）は「仕上げ」で RenderGraph の上で扱う | | 11-18 |

### 3.2 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-ENG-09 | フレーム・イン・フライトは 2〜3。定数とアップロードはフレームごとのリングバッファ。コマンドの記録は当面シングルスレッドで、パス単位の並列記録は「仕上げ」以降（本文は [10_RHI.md](10_RHI.md)） | 11-18 | 03 §4 |
| D-DBG-04 | Render Graph Viewer は、Unity の Render Graph Viewer と同じく、リソースとパスを並べて読み書きの種類と生存区間を示し、カリングされたパスも表示できる（本文は [29_RenderingDebugger.md](../エディタ/29_RenderingDebugger.md)） | 11-19 | 03 §13 |
| Q-DBG-02 | Render Graph の情報は、グラフの構成が変わったときと Paused にしたときに取る（統計は 4〜10 Hz）。推奨案の採用（06 §3.2） | 11-20 | 04 §3、06 §3.2 |
| Q-DBG-01 | Rendering Debugger のウィジェットに、Render Graph 用の行列表示を含む。推奨案の採用（06 §3.2） | 11-20 | 04 §3、06 §3.2 |
| FR-ECS-04（01 §21。D-ECS-03 の「（提案）」は、FR-ECS-04 が確定済みなので、確定として読む。2026-11-21、利用者の決定） | 描画はシステムが ECS から描画用のデータ（メッシュ、マテリアル、ライト、カメラ、Volume）を取り出して RenderGraph に渡す。RenderGraph のパスは ECS を直接見ない。FR-ECS-04 は Volume のコアと Inspector のあとに作る（U-02） | 11-20（U-02） | 01 §21、未確認事項 U-02 |
| D-PH-15 | 作業の計画の確認したいことは、おすすめの案で決める。この仕様書では、FR-RG-07、08 を `test_sponza`・1080p で測ること、FR-RG-08 で SCGI の Allocate、Schedule、Trace、Evict をコンピュートのキューに置くこと、FR-RG-06 のスナップショットの JSON の形、FR-RG-01 のテストシーン `test_render_graph` を反映した | 11-22 | 決定記録、作業の計画の決めたこと（FR-RG-01、FR-RG-06、FR-RG-07、FR-RG-08） |
| U-03-2 | NFR-07 は `test_sponza`・1080p・その時点で有効な機能を全部入れた状態で、GPU フレーム時間の平均が 16.6 ms 以下。基準機は RTX 3060 Ti（D-ENV-13 で RTX Spark N1X に替えた）。RenderGraph の最適化（エイリアス、Async Compute）はこの条件の下で行う（本文は [41_非機能.md](../品質/41_非機能.md)） | 11-20 | 未確認事項 U-03 |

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

未確定の項目は無い（2026-11-21 にすべて決め、未確定事項のファイルを消した）。
