# 29 Rendering Debugger

| 項目 | 内容 |
|---|---|
| 対象 | Rendering Debugger（パネルの登録の仕組み、各パネル、PIX キャプチャボタン）（FR-DBG-01〜11、D-DBG-01〜05） |
| 状態 | 確定（2026-11-21 に、未確定事項をすべて決めた） |
| 版 | v0.2（2026-11-20: マイルストーンの表記をなくした。2026-11-21: 未確定事項の決定を反映）（2026-11-22: 受け入れ条件と表示を合わせた（Hash Occupancy の確かめ方、Render Graph Viewer の行、エイリアスで減った量の定義、露出のヒストグラムを描く側）。D-DBG-06）（2026-11-22: S-14 に「選んだ画素の座標」と Reset Cache のボタンのウィジェットを足した。D-PH-15、D-EDT-16）（2026-11-30: 「選んだ画素の座標」は `Picked` の座標から書くことにした。D-EDT-40）（2026-12-03: 要件「PIX の HUD を出さない」を足した。D-DBG-08） |
| 作成日 | 2026-11-20 |
| 出典 | 草案 01 §16（FR-DBG）、02 S-07、S-08、S-14、03 §13（D-DBG）、04 と 06 §3.2、§3.3（Q-DBG）、未確認事項 U-01、U-03、U-11、[決定記録.md](../../1次情報/決定記録.md)（D-DBG-06、D-EDT-16、D-PH-15、D-DBG-08）、作業の計画の決めたこと（[FR-DBG-11](../../実装計画/13_SurfaceCacheGI/FR-DBG-11.md)）。優先順位は 03 > 06 > 01 > 02 > 00。2026-11-21 に、利用者が未確定事項の推奨（notes B、C の案を含む）を採用した（D-PH-10）。採用した中身は 3.5 節。 |

## 1. 目的と範囲

Rendering Debugger は、描画を作りながら確かめるための道具で、優先して作る（D-DBG-01）。パネル（タブ）とウィジェットを C++ から登録し、WPF が登録内容から画面を自動で組み立てる（D-DBG-02）。新しいデバッグ表示は、新しいファイルを書くだけで足せる。

### 作る

- 登録の仕組み（FR-DBG-01）。
- Display Stats、パスごとの GPU 時間、Render Graph Viewer、GPU メモリ。
- Volume パネル。
- Material / Lighting のデバッグ表示、PIX キャプチャボタン。
- トゥーン用パネル。
- 露出のヒストグラム、モーションベクトル、TAA の確認用の表示。
- GI パネル。

それぞれのパネルは、元のデータを出す機能のあとに作る（D-DBG-03。§4 の「パネルと、先に要る機能」の表）。作る順番は[実装計画](../../実装計画/README.md)に書く。

### 作らない

- ビューポート内のオーバーレイとしての表示（Dear ImGui）は、この仕様書では作らない。任意（[任意/描画](../任意/描画.md)）。登録の仕組みは共通にしておく（Q-DBG-03）。
- SCGI オーバーライドの拡張項目としての Debug View（Rendering Debugger に一本化。Q-DBG-05）。

### PIX の位置づけ

PIX は任意（U-03-3）。Rendering Debugger（FR-DBG-01〜11）は必須のまま。FR-DBG-08 は、PIX がある環境でキャプチャファイルが作れることを条件にし、無ければスキップする。PIX は、利用者が不具合の調査で手動で使う。

## 2. 要件

優先度は、D-SCOPE-14 により、すべて必須。

| 機能名 | 要件 | 優先度 | 受け入れ条件 | 出典 | ID |
| --- | --- | --- | --- | --- | --- |
| Rendering Debugger の登録の仕組み | 仕組み: パネル（タブ）とウィジェットを C++ から登録し、WPF が登録内容から画面を組み立てる。ウィジェットの変更はコマンドでエンジンに返す。登録内容の渡し方は 3.5 節 | 必須 | 登録内容から作られる ViewModel のテスト。「新しいパネルを足すときに既存ファイルの変更が 0」: テスト専用のダミーのパネルを C++ のテストの中だけに置き、自己登録の一覧に現れ、WPF の組み立てで画面の要素になることを確かめる。既存ファイルを触っていないかは、コードレビューの観点（自己登録の決まり、D-ENV-09）で見る（許可リストと `git diff` の方式は使わない） | 01 §16、D-DBG-02、D-EDT-09、S-07、未確定事項 N-29-02、N-29-07 の推奨（2026-11-21、利用者の決定） | FR-DBG-01 |
| Display Stats | Display Stats: FPS、CPU / GPU のフレーム時間とその履歴 | 必須 | 値の取得の単体テスト。UI 自動化（FlaUI）: FPS、CPU / GPU 時間の要素が存在し、再生中に 1 秒の間に表示の文字が 2 回以上変わる。ViewModel テスト: 履歴のグラフの点の数が、履歴の長さと一致する | 01 §16、Q-DBG-02、S-07、未確定事項 N-29-03 の推奨（2026-11-21、利用者の決定） | FR-DBG-02 |
| パスごとの GPU 時間 | パスごとの GPU 時間（タイムスタンプ、60 フレームの平均） | 必須 | `test_sponza`・1080p のヘッドレス実行で、最初の 120 フレームを捨て、続く 60 フレームの平均で、(a) カリングされないすべてのパスに、0 より大きい有限の時間が出る、(b) 全パスの時間の合計が、フレームの最初と最後のタイムスタンプの差と ±10% 以内（U-03-2）。アダプタ名に RTX Spark N1X（基準機。D-ENV-13）が含まれないときは、数値を記録して SKIP と書く（PASS に数えない） | 01 §16、D-RG-04、U-03、未確定事項 N-29-04 の推奨（2026-11-21、利用者の決定） | FR-DBG-03 |
| Render Graph Viewer | Render Graph Viewer: リソースとパスの表、読み書きの種類（R / W / RW）、生存区間、カリングされたパスの表示切替、パスの絞り込み、選んだパスの詳細（種類、読み書き、キュー）。Live / Paused を切り替えられる | 必須 | FR-RG-06 の出力（[11_RenderGraph](../描画/11_RenderGraph.md)）と表示が一致する。ViewModel テスト: Live / Paused の切り替えで更新が止まること、カリングされたパスの表示切替、パスの絞り込みを、行の集合で確かめる。UI 自動化（FlaUI）は、行数とパス名の一致だけを見る。ここでの「行」はパスの行としてテストし、表示は S-07 の図のとおりにする（D-DBG-06） | 01 §16、D-DBG-04、Q-DBG-02、S-07、未確定事項 N-29-03 の推奨（2026-11-21、利用者の決定）、D-DBG-06 | FR-DBG-04 |
| GPU メモリ表示 | GPU メモリ: D3D12MA の使用量と予算、エイリアスで減った量。エイリアスで減った量は、トランジェントリソースの大きさの合計から、エイリアスに使ったヒープの大きさの合計を引いた値（D-DBG-06） | 必須 | 値が D3D12MA の統計と一致する | 01 §16、S-07、D-DBG-06 | FR-DBG-05 |
| Volume デバッグパネル | Volume パネル: カメラを選ぶと、影響している Volume（Mode、Priority、Weight、影響度）と、コンポーネントのパラメータごとに各 Volume の値と最終値を出す。Volume の名前は `Guid` から引く。Default Profile が無い場合はパネルに `null` を渡す。パラメータの表の並びは S-08 の注 | 必須 | 表示の値が VolumeManager の CPU テストの期待値と一致する | 01 §16、D-DBG-05、S-08、D-PH-31 による自己解決（`3306707`） | FR-DBG-06 |
| Material / Lighting のデバッグ表示 | Material / Lighting のデバッグ表示（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割など） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行）。Scene View の Debug の設定と共有する（Q-DBG-04） | 01 §16、Q-DBG-04、S-07 | FR-DBG-07 |
| PIX キャプチャボタン | PIX キャプチャボタン（次のフレームをキャプチャする）。ヘッドレス実行の `--pix-capture` は `--pix` と `--scene` と併用し、2 フレーム目をキャプチャする。1 フレーム目では Debug Layer のメッセージ（ID 1422）が出る | 必須（ボタン）。PIX の実行は任意 | PIX がある環境でキャプチャファイルが作れる。PIX が無い環境ではスキップ（U-03-3）。PIX の GPU キャプチャ用の DLL（`WinPixGpuCapturer.dll`）が PIX のインストール先に見つかるときだけ実行し、ボタンのコマンドで次のフレームをキャプチャして、10 秒以内に、サイズが 0 より大きい `.wpix` ができる。PIX が無い環境では SKIP と結果に書き、PASS に数えない。「キャプチャを要求」の状態を作るところは、PIX が無くても ViewModel テストで確かめる。PIX は着手前に用意する（U-15）ので、「検証済み」は PIX がある環境での実行を根拠にする | 01 §16、U-03、未確定事項 N-29-05 の推奨（2026-11-21、利用者の決定）、D-PH-31 による自己解決（`edb5543`） | FR-DBG-08 |
| トゥーン用デバッグパネル | トゥーン用パネル（シェーディングの段階、アウトラインだけの表示など） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行） | 01 §16、S-07 | FR-DBG-09 |
| 露出ヒストグラムと TAA 確認表示 | 露出のヒストグラム（Exposure（自動・物理カメラ）のあと）、モーションベクトル、TAA の確認用の表示（TAA とジッタのあと）。露出のヒストグラムは、ランタイムが画面に重ねて描く（D-DBG-06） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行） | 01 §16、S-07、D-DBG-06 | FR-DBG-10 |
| GI デバッグパネル | GI パネル: GI Only、Cell Index、Sample Count、Patch Age、Hash Occupancy（グラフ）、レイの可視化。レイの可視化の画素は、パネルのウィジェット「選んだ画素の座標」で選ぶ（Scene View のクリックがその値を書き、テストは座標を直接与える）。Reset Cache のボタンのウィジェットを持つ（Lighting ウィンドウの Reset Cache（FR-LGT-02）は、新しいメッセージを作らず、このウィジェットを `DebugSetWidget` で押す。D-EDT-16） | 必須 | 表示ごとの画像テスト（D-TST-04 の画像テスト行）。画像テストは、ランタイムが描く表示だけにする。Hash Occupancy（WPF のグラフ）は、値を CPU のテストと ViewModel のテストで確かめる（[40_検証](../品質/40_検証.md) §3.6 は UI の画素を比べない。D-DBG-06） | 01 §16、D-GI-09、Q-DBG-05、S-14、D-DBG-06、D-EDT-16、作業の計画の決めたこと（FR-DBG-11。D-PH-15） | FR-DBG-11 |
| PIX の HUD を出さない | PIX のキャプチャ用 DLL（`WinPixGpuCapturer.dll`）を読み込んだら、`PIXSetHUDOptions(PIX_HUD_SHOW_ON_NO_WINDOWS)` を呼び、PIX の HUD（キャプチャの回数と Frame Time）をビューに出さない。キャプチャ（FR-DBG-08）はできるまま。呼び出しが失敗しても、警告のログを出して続ける（D-DBG-08） | 必須 | PIX がある環境で、DLL を読み込んだあとの `PIXSetHUDOptions` の呼び出しが成功を返し、そのあとも FR-DBG-08 のキャプチャのテストが通る。PIX が無い環境ではスキップ（FR-DBG-08 と同じ）。HUD の見た目は自動では見ない | D-DBG-08（2026-12-03、利用者の指摘） | FR-DBG-13 |

注:

- 画像テストの正解は、すべて作り終えたあとに、利用者がまとめて承認する（D-PH-09）。承認までは「候補との差」で判定する（U-03-4）。
- 画像テストの許容値は D-TST-04（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255。決定的なパス、同じマシン）。
- FR-DBG-03 の ±10% と、FR-DBG-08 の「PIX がある環境だけ」は、未確認事項 U-03 の決定。01 の本文（「おおむね一致する」、PIX が必須の書き方）は古いが、草案は実装の根拠にしない（[documents.md](../../rules/documents.md)）ので、この仕様書を正とする（2026-11-21）。
- SKIP は合格に数えない。理由付きで別に数え、最後の人の確認で、要件ごとに扱いを決める（未確定事項 P-40-04 の推奨。2026-11-21、利用者の決定。[40_検証](../品質/40_検証.md)）。

FR-DBG-07 の Material と Lighting のデバッグ表示は同時に選べない。「ライティングのみ」と「CSM の分割」には固定露出とトーンマップを適用する。FR-DBG-08 の UsePix は Auto / On / Off、既定 Auto ではキャプチャ DLL が見つかったときだけ PIX を有効にする。（D-DOC-110）

FR-DBG-10 の露出ヒストグラムは Scene View とヘッドレスの最終出力に重ねる。Game View には重ねない。（D-DOC-111）

## 3. 決定事項

### 3.1 03 の決定（D-DBG）

| ID | 決定 | 理由・根拠 | 日付 | 出典 |
|---|---|---|---|---|
| D-DBG-01 | Rendering Debugger は優先して作る（「エディタの土台」から） | 描画を作りながら確かめるための道具 | 11-19 | 03 §13 |
| D-DBG-02 | Unity と同じく、パネル（タブ）とウィジェットをコードから登録する作りにする。C++ 側で登録し、WPF が登録内容から画面を自動で組み立てる。新しいデバッグ表示は新しいファイルを書くだけで足せる | D-ENV-09 を守れる | 11-19 | 03 §13 |
| D-DBG-03 | 作る順番は下の表の通り | 依存する機能ができた時点で足す | 11-19 | 03 §13 |
| D-DBG-04 | Render Graph Viewer は、Unity の Render Graph Viewer と同じく、リソースとパスを並べて読み書きの種類と生存区間を示し、カリングされたパスも表示できる | | 11-19 | 03 §13 |
| D-DBG-05 | Volume パネルは、各 Volume の重みとブレンド後の値を示す（Unity の Rendering Debugger にも Volume 用のパネルがある） | 最初のゴール（Volume のブレンド）の検証に使える | 11-19 | 03 §13 |

D-DBG-03 の「下の表」は、§4 の「パネルと、先に要る機能」の表にまとめた。作る順番は[実装計画](../../実装計画/README.md)に書く（D-PH-08）。

### 3.2 関連する決定

| ID | 決定 | 日付 | 出典 |
|---|---|---|---|
| D-RG-04 | 全パスに PIX マーカーとタイムスタンプを入れる。理由: Rendering Debugger でパスごとの GPU 時間を出す | 11-18 | 03 §7 |
| D-EDT-09 | パネル、CustomEditor、PropertyDrawer は C# の属性で自己登録する。エンジン側の VolumeComponent、RenderFeature、デバッグパネルは C++ のマクロで自己登録する。理由: 既存ファイルを触らずに機能を足せる（D-ENV-09） | 11-19 | 03 §12 |
| D-ENV-09 | 機能はマクロ（C++）や属性（C#）による自己登録で足し、既存ファイルを触らない。理由: D-ENV-07 を守るため | 11-18（属性は 11-19） | 03 §3 |
| D-ENG-05（該当部分） | ライブラリ: WinPixEventRuntime（任意で Tracy） | 11-18 | 03 §4 |
| D-ENG-08 | Dear ImGui 1.93（docking ブランチ）と ImGuizmo は、エンジン側でビューポートの中だけに使う（ギズモ、Stats、アイコンなど） | 11-19 | 03 §4 |
| D-GI-09 | GI のデバッグ表示は Rendering Debugger の GI パネルにまとめる。Lighting ウィンドウには状態と統計だけを置く | 11-19 | 03 §10 |
| D-PH-02 | 最初のゴール: Hierarchy・Inspector・Scene View が動き、Global Volume のオーバーライドを追加・編集・保存できる。Rendering Debugger で、パスごとの GPU 時間・Render Graph・Volume のブレンド結果を確認できる | 11-18（11-19 更新） | 03 §14 |
| D-TST-04（画像テスト行） | 画像テスト（決定的なパス、同じマシン）: 平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 | 11-18 | 03 §15 |
| D-SCOPE-14 | 完成の定義は、01 の §2〜§18、§21、§22 の全範囲。（U-09 により、NFR を含め、任意・ストレッチ項目を除く） | 11-20 | 03 §2、U-09 |

### 3.3 04 の決定（06 §3.2、§3.3）

| ID | 決定 | 出典 |
|---|---|---|
| Q-DBG-01 | ウィジェットの種類: enum、bool、int、float、ボタン、読み取り専用の値、表、折れ線グラフ、Render Graph 用の行列表示 | 04、06 §3.2 |
| Q-DBG-02 | 値を更新する間隔: 統計は 4〜10 Hz。Render Graph はグラフの構成が変わったときと Paused にしたときに取る | 04、06 §3.2 |
| Q-DBG-03 | ビューポート内のオーバーレイとしても出すか: 後回し（「仕上げ」のとき）。登録の仕組みは共通にしておく（Unity の Rendering Debugger もビルド後にオーバーレイで使える）。2026-11-21: 任意にした（[任意/描画](../任意/描画.md)。完成の定義に入らない） | 04、06 §3.3 |
| Q-DBG-04 | Scene View の Debug（描画モード切替とデバッグ表示。FR-SV-08）と Material / Lighting パネルの関係: 設定を共有する（片方で変えるともう片方に反映） | 04、06 §3.3 |
| Q-DBG-05 | SCGI オーバーライドの拡張項目 Debug View は、Rendering Debugger に一本化する（D-GI-09 に合わせ、計画書 v0.1 §8.5 の Debug View は持たない） | 04、06 §3.3 |
| Q-DBG-06 | Rendering Debugger の既定の置き場所: 下段のタブ（S-01）。Window メニューから別ウィンドウでも開ける | 04、06 §3.2 |

### 3.4 利用者の確認（未確認事項）

| ID | 決定 | 出典 |
|---|---|---|
| U-03（2） | FR-DBG-03 は、全パスの時間が出て、合計がフレームの GPU 時間の ±10% 以内。基準機は RTX 3060 Ti（確認済み。D-ENV-13 で RTX Spark N1X に替えた）。実測で守れないときは、閾値を直すか最適化する（直すときは 03 の変更履歴に残す） | 未確認事項 U-03 |
| U-03（3） | PIX は任意に揃える。Rendering Debugger（FR-DBG-01〜11）は必須のまま。FR-DBG-08 は「PIX がある環境でキャプチャファイルが作れる。無ければスキップ」に、「PIX で見る」条件（FR-RG-05、07、08、FR-GI-07）は自前の計測での判定に替える。PIX は利用者が不具合の調査で手動で使う | 未確認事項 U-03 |
| U-03（4、5） | golden は、機能のまとまりが 1 つ動いたときにまとめて承認する。タスクの状態は 4 つ。UI 自動化を導入する（道具と範囲は 2026-11-21 に決めた。[22_エディタ共通.md](22_エディタ共通.md) 3.1 節）。D-PH-09 で、承認は「すべて作り終えたあとにまとめて行う」に、作業の単位は要件に変わった（状態は[実装計画](../../実装計画/README.md)の「状態の欄」） | 未確認事項 U-03、03 D-PH-09 |
| U-01 | 「PBR ライティングと影」と「空、時刻、SH9」を分け、作る順は「PBR ライティングと影」→「セルルック、スキニング、アニメーション」→「空、時刻、SH9」。作る順番は[実装計画](../../実装計画/README.md)に書く（D-PH-08） | 未確認事項 U-01、03 D-PH-08 |
| U-14（1） | メッセージと型情報は C++ の 1 か所を正とし、C# 側はビルド時に生成する（D-ECS-05、Q-EDT-11 と同じ考え方）。U-11 の「Rendering Debugger の動的なスキーマの渡し方」は、2026-11-21 に決めた（3.5 節） | 未確認事項 U-14、U-11 |

### 3.5 2026-11-21 に決めたこと（未確定事項の推奨。利用者の決定。D-PH-10）

| 項目 | 決定 | 出典 |
|---|---|---|
| 登録内容（動的なスキーマ）の渡し方 | 2 層に分ける。定義（パネル、タブ、ウィジェットの種類と並び）は型情報のファイルに入れず、接続したあとにエディタが `DebugGetPanels` で取る。変わったら、ランタイムが `DebugPanelsChanged{revision}` を送り、エディタが取り直す。値は、`DebugSubscribe` した見えているパネルの分だけ `DebugValues` で送る（既定 5 Hz、Stats は 10 Hz まで）。ウィジェットの定義は、コンポーネントの型情報と同じ語彙（`ftype`、`meta`、`visibleIf`）を使う（[25_Inspector.md](25_Inspector.md) 3.4 節）。書き込み（`DebugSetWidget`）は `revision` を付け、違えばランタイムが `StaleRevision` を返す。通信の細部は [21_通信と同期.md](21_通信と同期.md) | 未確定事項 N-29-07 の推奨（notes C §8.4）。2026-11-21、利用者の決定 |
| 「既存ファイルの変更が 0」の確かめ方 | テスト専用のダミーのパネルで、自己登録と画面の組み立てを確かめる。既存ファイルを触っていないかは、コードレビューの観点で見る。許可リストと `git diff` の方式は使わない（タスク表を使わないので、許可リストの置き場が無い。D-PH-09） | 未確定事項 N-29-02 の推奨。2026-11-21、利用者の決定 |
| ビューポート内のオーバーレイ | Dear ImGui でゲーム画面の上に重ねる表示は、任意（[任意/描画](../任意/描画.md)）。完成の定義に入らない | 未確定事項 N-29-06 の推奨。2026-11-21、利用者の決定 |
| 01 の本文が古い件 | 仕様書は U-03 の決定（±10%、PIX がある環境だけ）のままにする。01 は草案で実装の根拠にしないので、食い違いとして残さない | 未確定事項 K-29-01 の推奨。2026-11-21、利用者の決定 |

### 3.6 2026-11-22 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-DBG-06 | Rendering Debugger の受け入れ条件と表示を合わせる。GI デバッグパネル（FR-DBG-11）の Hash Occupancy（WPF のグラフ）は、値を CPU のテストと ViewModel のテストで確かめ、画像テストはランタイムが描く表示だけにする（40_検証 §3.6 は UI の画素を比べない）。Render Graph Viewer（FR-DBG-04）の「行」はパスの行としてテストし、表示は S-07 の図のとおりにする。Console の件数のボタン（S-06。[27_Console.md](27_Console.md)）は Unity と同じ独立した ON / OFF。GPU メモリ表示（FR-DBG-05）の「エイリアスで減った量」は、トランジェントリソースの大きさの合計からエイリアスに使ったヒープの大きさの合計を引いた値。露出のヒストグラム（FR-DBG-10）はランタイムが画面に重ねて描く | 決定記録（11-22） |

### 3.7 2026-11-22 の決定（作業の計画の決めたこと。D-PH-15）

| ID | 決定 | 出典 |
|---|---|---|
| D-PH-15（該当部分） | 作業の計画の「確認したいこと」を、おすすめの案で決めた。この仕様書に関わるもの（GI デバッグパネル FR-DBG-11）: (1) Hash Occupancy のグラフは、ランタイムが送る値が GPU から読み戻した値と一致することを CPU テストで、グラフの ViewModel が値を並べることを ViewModel テストで確かめる。画像テストは、ランタイムが描く 4 つの表示とレイの可視化だけにする（D-DBG-06 と同じ）。(2) レイの可視化の画素は、パネルのウィジェットに「選んだ画素の座標」を持たせて選ぶ。Scene View のクリックはその値を書き、テストは座標を直接与える | 決定記録（11-22）、作業の計画の決めたこと（FR-DBG-11）。利用者の指示（2026-11-22）:「これからはすべておすすめどおりで決めて、ループしてほしい」 |
| D-EDT-16（該当部分） | Lighting の値と Reset Cache（FR-LGT-02）と Active Override（FR-LGT-03）は、新しいメッセージを作らず `DebugSubscribe` / `DebugValues` / `DebugSetWidget` を使い、Reset Cache はボタンのウィジェットにする（S-14 の Reset Cache） | 決定記録（11-22） |

### 3.8 2026-11-30 の決定（決定記録）

| ID | 決定 | 出典 |
|---|---|---|
| D-EDT-40（該当部分） | Scene View のクリックの座標は、イベント `Picked{viewId, guid, ctrl, shift, x, y}` の x と y（ビューの物理ピクセル）で届く。GI パネルが開いているとき、エディタはそれを「選んだ画素の座標」に `DebugSetWidget` で書く（FR-DBG-11） | 決定記録 D-EDT-40（2026-11-30） |

## 4. 画面

02 の S-07、S-08、S-14 をそのまま写す（S-14 には、2026-11-22 に Selected Pixel と Reset Cache を足した。3.7 節）。

### S-07 Rendering Debugger（Render Graph Viewer とパスの時間）

```text
+--------------------------------------------------------------------------------------+
| Rendering Debugger                                                                   |
| Camera [Main Camera v]   [Live | Paused]   [Capture (PIX)]   [Reset]                 |
+--------------------+-----------------------------------------------------------------+
| Display Stats      | Render Graph Viewer     [Filter passes]   [x] Show culled       |
| Render Graph     * |                                                                 |
| Memory             | Resource \ Pass Depth GBuf  Shdw  GTAO  SCGI  Light Post        |
| Volume             | Depth           W     R     .     R     R     R     .           |
| Material           | GBuffer0-3      .     W     .     R     R     R     .           |
| Lighting           | ShadowMap       .     .     W     .     .     R     .           |
| Toon               | AO (half)       .     .     .     W     .     R     .           |
| Post / TAA         | PatchCache      .     .     .     .     RW    .     .           |
| GI                 | GI (resolved)   .     .     .     .     W     R     .           |
|                    | SceneColor      .     .     .     .     .     W     R           |
|                    | Output          .     .     .     .     .     .     W           |
|                    | W write   R read   RW read-write   . not used                   |
|                    +-----------------------------------------------------------------+
|                    | Selected pass: SCGI Trace                                       |
|                    | Compute + RayQuery (DXR 1.1), indirect dispatch                 |
|                    | Reads: Patch Cache, TLAS, Sky SH   Writes: Patch Cache          |
|                    | Queue: Graphics (Async Compute later)                           |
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
- 上の行: 対象のカメラ、Live / Paused、Capture (PIX)（PIX キャプチャボタン（FR-DBG-08）を作ってから）、Reset。
- Render Graph Viewer: 行がリソース、列がパス。W / R / RW で読み書きを示すので、生存区間（最初に書くパスから最後に読むパスまで）が分かる。Show culled でカリングされたパスも出す。
- 図の列は簡略化している。SCGI の列は Allocate / Schedule / Trace / Evict / Resolve の 5 パスをまとめたもの。
- 下の段は、選んだパスの詳細と、パスごとの GPU 時間（60 フレームの平均）。
- 図は、Surface Cache GI ができたあとの例。Display Stats、パスごとの GPU 時間、Render Graph Viewer、GPU メモリ表示を作った時点では、その時点にある数個のパスだけが出る。
- 図の Async Compute は、Async Compute へのパス振り分け（FR-RG-08）を作ったあとのこと。

パネルと、先に要る機能（D-DBG-03）:

| パネル | 内容 | 先に要る機能 |
|---|---|---|
| Display Stats | FPS、CPU / GPU のフレーム時間と履歴 | 登録の仕組み（FR-DBG-01） |
| Render Graph | Render Graph Viewer とパスごとの GPU 時間 | 登録の仕組み（FR-DBG-01）、PIX マーカーとタイムスタンプ（FR-RG-05）、Render Graph 情報のデバッガ連携（FR-RG-06） |
| Memory | D3D12MA の使用量と予算、エイリアスで減った量（定義は FR-DBG-05） | 登録の仕組み（FR-DBG-01） |
| Volume | S-08 | Volume のコア（FR-VOL-01） |
| Material | Albedo / Normal / Smoothness / Metallic / Ambient Occlusion など | Deferred 描画の骨格（FR-RND-01） |
| Lighting | ライティングのみ、CSM の分割など | Deferred 描画の骨格（FR-RND-01）、影（FR-RND-04） |
| Toon | シェーディングの段階、アウトラインだけの表示など | MToon のシェーディング（FR-TOON-02）、トゥーンのアウトライン（FR-TOON-04） |
| Post / TAA | 露出のヒストグラム、モーションベクトル、TAA | Exposure（自動・物理カメラ）（FR-PP-03。露出のヒストグラム）、TAA とジッタ（FR-RND-06。モーションベクトル、TAA） |
| GI | S-14 | Surface Cache GI（FR-GI-03、04） |

### S-08 Rendering Debugger: Volume パネル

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
- 下の表の図は値の例。実際の表は `parameter`、`source`、`value`、`override` の 4 列で、1 行に 1 つの値を表示する。パラメータごとに Default、各 Volume、Result の順に行を並べる。
- 図の例では、Global Volume（t = 1）のあとに Hall_Box（t = 0.36）を適用する。Intensity は 0.6 + (1.2 − 0.6) × 0.36 = 0.816 になる。

### S-14 Rendering Debugger: GI パネル

```text
+--------------------------------------------------------------------------------------+
| Rendering Debugger > GI                                                              |
+--------------------------------------------------------------------------------------+
| Debug View   ( ) Off   ( ) GI Only   (o) Cell Index   ( ) Sample Count               |
|              ( ) Patch Age                                                           |
| [ ] Ray visualization (click a pixel in Scene View to draw the rays of its patch)    |
| Selected Pixel  X [640   ]  Y [360   ]   (written by a click in Scene View)          |
| [ Reset Cache ]                                                                      |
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

- Debug View で表示を切り替える（GI Only、Cell Index、Sample Count、Patch Age）。Hash Occupancy は、容量不足に気づくためのグラフ（WPF で描く。値は CPU のテストと ViewModel のテストで確かめる。D-DBG-06）。
- Ray visualization を ON にすると、Scene View でクリックした画素のパッチから出たレイを線で描く。
- Selected Pixel は「選んだ画素の座標」のウィジェット。GI パネルを開いているとき、Scene View でクリックした画素の座標を、エディタが `DebugSetWidget` で書く（クリック選択（FR-SV-04）の経路。座標は、ランタイムが返すイベント `Picked{viewId, guid, ctrl, shift, x, y}` の x と y。D-EDT-40）。テストは座標を直接与える。02 の S-14 には無い欄で、2026-11-22 に足した（3.7 節。座標の値は例）。
- Reset Cache はボタンのウィジェット。Lighting ウィンドウの Reset Cache（「Realtime GI の状態パネル」FR-LGT-02。[30_LightingとGameView.md](30_LightingとGameView.md)）も、このウィジェットを `DebugSetWidget` で押す（D-EDT-16）。02 の S-14 には無い欄で、2026-11-22 に足した。

## 5. 他の仕様書への依存

- [11_RenderGraph](../描画/11_RenderGraph.md): FR-RG-05（PIX マーカーとタイムスタンプ）、FR-RG-06（Render Graph Viewer の元データ）。
- [12_描画](../描画/12_描画.md): Material / Lighting のデバッグ表示の元になる GBuffer、ライティング、CSM。
- [13_Volume](../描画/13_Volume.md): VolumeManager（Volume パネルの期待値）。
- [14_ポストプロセス](../描画/14_ポストプロセス.md): 露出のヒストグラム、TAA、モーションベクトル。
- [15_SurfaceCacheGI](../描画/15_SurfaceCacheGI.md): GI パネルの元データ（Hash Occupancy、Patch Age など）。
- [16_セルルックとスキニング](../キャラクター/16_セルルックとスキニング.md): トゥーン用パネルの元データ。
- [20_ECS](../基盤/20_ECS.md)、[21_通信と同期](21_通信と同期.md): パネルの登録内容の受け渡し、ウィジェットの変更のコマンド、統計の更新間隔。
- [22_エディタ共通](22_エディタ共通.md): 下段のタブ（Q-DBG-06）、Window メニュー。
- [23_SceneView](23_SceneView.md): Scene View の Debug の設定（FR-SV-08。Q-DBG-04 で共有）、ビューポート内の ImGui（D-ENG-08）。
- [30_LightingとGameView](30_LightingとGameView.md): Lighting ウィンドウ（FR-LGT-02 の「Rendering Debugger を開くボタン」と、表示の値の一致）。
- [40_検証](../品質/40_検証.md): 画像テスト、golden の承認、D-TST-04。
- [41_非機能](../品質/41_非機能.md): NFR-07（性能）。パスごとの予算は Rendering Debugger の計測を見て決める（Q-RND-01）。

## 6. 未確定事項

未確定の項目は無い（2026-11-21 にすべて決め、未確定事項のファイルを消した）。
