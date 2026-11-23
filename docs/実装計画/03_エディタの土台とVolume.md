# 03 エディタの土台と Volume

| 項目 | 内容 |
|---|---|
| 位置づけ | 作る順番の 3 番目。前: [描画の基盤](02_描画の基盤.md)、次: [PBR ライティングと影](06_PBRライティングと影.md)（04 と 05 は、2026-11-22 にこのまとまりに合わせた。D-PH-14） |
| 使い方 | 状態の欄の意味と進め方は [README](README.md)。進み具合と次の要件は `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1` |

エディタとランタイムの通信、ECS、Inspector、Volume のコア、描画データの受け渡し、GUID とシーンの保存、時間と再生、Scene View、Hierarchy、Project、Console、配置の操作、Rendering Debugger の最初の版。

- どの要件も、それより前の要件だけで作れて確かめられる順に並べた（D-PH-14）。互いに依存する組（FR-INS-06 と FR-VOL-03）は隣り合わせ、2 つがそろってから一緒に確かめる（D-PH-16）。土台 → Inspector → Volume のコア → 描画データ、GUID、シーンの保存 → Scene View と Hierarchy → Rendering Debugger の順。
- 最初に、型情報の登録と C# 側の生成を作り、すぐに通信と同期の最小構成を通す。
- Volume を扱う部分を含む要件（作成メニュー、ビューポート内の表示、ファイル監視、アセットの新規作成、GUID と .meta、描画データの受け渡し）は、Volume のコアと Inspector（FR-VOL-01〜03、FR-INS-06）のあとに置く（未確認事項 U-02、D-PH-08）。
- 元の 04 と 05 から移した 17 件の作業の計画は「骨組み」のまま。着手するときに詳細に書き足す（D-PH-13、D-PH-14）。

| 機能名 | ID | 仕様書 | 補足 | 状態 |
|---|---|---|---|---|
| C# の単体テスト | FR-TST-03 | [40_検証](../仕様書/品質/40_検証.md) | [作業の計画](03_エディタの土台とVolume/FR-TST-03.md) | 検証済み |
| エンティティとコンポーネントの構造 | FR-ECS-01 | [20_ECS](../仕様書/基盤/20_ECS.md) | [作業の計画](03_エディタの土台とVolume/FR-ECS-01.md) RESULT: PASS - L0 and L1 only (doctest 48 passed) | 検証済み |
| コンポーネントの型情報（Reflection）登録 | FR-ECS-05 | [20_ECS](../仕様書/基盤/20_ECS.md) | [作業の計画](03_エディタの土台とVolume/FR-ECS-05.md) RunTests Debug: RESULT: PASS - L0 and L1 only. L2 is not implemented yet. (doctest 73 件合格) | 検証済み |
| 型情報の書き出しと Inspector 生成 | FR-EDT-02 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | C# 側の生成の仕組みは、プロセス分離（FR-EDT-01）より先に要る（U-14-1）。生成物はビルドで `Build/` に書き、L1 がリポジトリと比べる。更新は `Tools/sd.ps1 protocol`（D-EDT-20）。[作業の計画](03_エディタの土台とVolume/FR-EDT-02.md) RESULT: PASS - L0 and L1 only (L2 は FR-TST-01 まで未実装) | 検証済み |
| エディタとランタイムのプロセス分離 | FR-EDT-01 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | 型情報の生成（FR-EDT-02）のすぐあとに通す（06 C-2、04 R-13）。[作業の計画](03_エディタの土台とVolume/FR-EDT-01.md) RESULT: PASS - L0 and L1 only (L2 は FR-TST-01 まで未実装)。Editor.exe は待ち受け未実装（FR-EDT-13）のため、実機の接続は TcpListener を相手に Runtime.exe --editor で確認 | 検証済み |
| ドッキングとレイアウトの復元 | FR-EDT-04 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-04.md) RESULT: PASS - L0, L1 and L2 UI automation. L2 image tests are not implemented yet. | 検証済み |
| メニュー・ツールバー・ステータスバー | FR-EDT-05 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-05.md) RunTests Debug は RESULT: PASS だが、S-01 の並びとアイコンの字形の目視（スクリーンショット）は未検証。 | 実装済み・未検証 |
| Unity 風ダークテーマ | FR-EDT-06 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-06.md) 受け入れ条件 1〜3 は PASS（RunTests の FAIL は既知の FrameResourcesTests.cpp(107) の 2 件のみ）。日本語フォントのスクリーンショットは未確認。 | 検証済み |
| 親子関係と Transform システム | FR-ECS-02 | [20_ECS](../仕様書/基盤/20_ECS.md) | [作業の計画](03_エディタの土台とVolume/FR-ECS-02.md) RESULT: FAIL（既知の FrameResourcesTests.cpp(107) の 2 件のみ。ほかは PASS）。受け入れ条件 1 は PASS。 | 実装済み・未検証 |
| システムの自己登録と毎フレーム実行 | FR-ECS-03 | [20_ECS](../仕様書/基盤/20_ECS.md) | [作業の計画](03_エディタの土台とVolume/FR-ECS-03.md) RESULT は FR-RHI-03 の既知のメモリ増加 CHECK 2 件のみ FAIL、ほかは PASS（doctest 254/256）。 | 検証済み |
| エディタ側のデータ保持 | FR-ECS-06 | [20_ECS](../仕様書/基盤/20_ECS.md) | シーンのファイルは Unity と同じ YAML（D-ENG-59）。コンポーネントの fileID に要る C# の hash64 もここで作る（D-PH-17）。[作業の計画](03_エディタの土台とVolume/FR-ECS-06.md) RunTests Debug は FrameResourcesTests.cpp(107) の既知 2 件以外 PASS（C# 193 件、doctest 265/267）。 | 検証済み |
| 編集結果とランタイム応答のやり取り | FR-EDT-03 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-03.md) RunTests Debug: L0 全 PASS、C# xUnit 238 件 PASS、C++ doctest は既知の FrameResourcesTests.cpp(107) の 2 件のみ FAIL。L2 は揺れる（初回は新規候補で FAIL、再実行で UI automation 8 件 PASS・画像 PASS）。 | 検証済み |
| 接続時の版・型情報ハッシュ照合 | FR-EDT-16 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-16.md) RESULT: PASS - L0, L1 and L2 UI automation. L2 image tests are not implemented yet。 | 検証済み |
| ランタイム接続の管理と状態表示 | FR-EDT-13 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-13.md) Debug の RunTests は FR-RHI-03 の既知 2 件以外 PASS（xUnit 268、FlaUI 12、doctest 297/299）。Connected までの時間 0.035 s。起動の変わり目は短い間隔で読み、--init-delay-ms で RuntimeReady を遅らせて確かめた。 | 検証済み |
| パネル・エディタ拡張の属性とマクロ登録 | FR-EDT-11 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-11.md) RESULT: Debug は既知の FrameResourcesTests のメモリ増加 CHECK 2 件以外 PASS（xUnit 274、UI 12）。 | 検証済み |
| ログとシェーダエラーの Console 表示 | FR-EDT-12 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-12.md) L2 の画像テストは FR-TST-01 前で未検証。起動ログのステータスバー表示の目視は未実施。 | 実装済み・未検証 |
| Console のログ一覧 | FR-CON-01 | [27_Console](../仕様書/エディタ/27_Console.md) | [作業の計画](03_エディタの土台とVolume/FR-CON-01.md) ViewModel テストは PASS。ランタイム接続での起動ログ表示と 256 件バッチの UI は未確認。 | 実装済み・未検証 |
| 全編集操作の Undo / Redo | FR-EDT-08 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-08.md) Debug の RunTests で C# xUnit 288 件・L2 FlaUI 12 件成功（C++ の FR-RHI-03 メモリ増加 CHECK 2 件は既知の FAIL）。 | 検証済み |
| Inspector のヘッダ | FR-INS-01 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](03_エディタの土台とVolume/FR-INS-01.md) RunTests Debug: C# 333 件 PASS、L0 PASS、L2 PASS。C++ の FAIL は既知の FR-RHI-03 の 2 件のみ。 | 検証済み |
| コンポーネントの折りたたみヘッダと行 | FR-INS-02 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](03_エディタの土台とVolume/FR-INS-02.md) ShellBrowser で実際にブラウザが開くことの確認とスクリーンショットが未検証。 | 実装済み・未検証 |
| 型情報からの自動表示 | FR-INS-03 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | アセット参照の型は GUID と .meta（FR-PRJ-05）が要るので、その受け入れ条件は「アセット参照フィールドの割り当て」（FR-INS-07）で確かめる（D-PH-20）。[作業の計画](03_エディタの土台とVolume/FR-INS-03.md) xUnit 380 件 PASS、FlaUI 12 件 PASS、doctest は既知の FrameResourcesTests.cpp(107) 2 件のみ FAIL。 | 検証済み |
| Add Component | FR-INS-04 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](03_エディタの土台とVolume/FR-INS-04.md) ポップアップの見た目とランタイム連携の実機確認は未検証。 | 実装済み・未検証 |
| 基本コンポーネントの Inspector 表示 | FR-INS-05 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | Mesh Renderer の Materials の行の受け入れ条件は FR-INS-07 で確かめる（D-PH-20）。UI テスト用の Editor.exe の `--test-scene` と `--select` はここで作る（D-EDT-19）。[作業の計画](03_エディタの土台とVolume/FR-INS-05.md) RESULT: FAIL は FR-RHI-03 のメモリ増加の既知 2 件のみ。xUnit 450、UI 15 件成功。 | 検証済み |
| Volume のコア | FR-VOL-01 | [13_Volume](../仕様書/描画/13_Volume.md) | [作業の計画](03_エディタの土台とVolume/FR-VOL-01.md) Debug の RunTests は FR-RHI-03 の既知のメモリ増加 CHECK 2 件のみ FAIL。Release は未実行。 | 実装済み・未検証 |
| Volume Profile の保存と読み込み | FR-VOL-02 | [13_Volume](../仕様書/描画/13_Volume.md) | [作業の計画](03_エディタの土台とVolume/FR-VOL-02.md) Debug の RunTests は FR-RHI-03 の既知の CHECK 2 件のみ FAIL。Release は未検証。 | 実装済み・未検証 |
| Volume の Inspector | FR-INS-06 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | [作業の計画](03_エディタの土台とVolume/FR-INS-06.md) 受け入れ条件 1〜3 は PASS。RunTests は既知の FAIL（FR-RHI-03 メモリ CHECK 2 件と Layout の UI テスト 1 件）のため未検証。 | 実装済み・未検証 |
| テスト用ダミーオーバーライド | FR-VOL-03 | [13_Volume](../仕様書/描画/13_Volume.md) | [作業の計画](03_エディタの土台とVolume/FR-VOL-03.md) RunTests Debug: L0 全 PASS、C# 562 件、UI 19 件 PASS、C++ doctest は既知の FR-RHI-03 の 2 件のみ FAIL。 | 検証済み |
| Project のフォルダツリーとアセット一覧 | FR-PRJ-01 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](03_エディタの土台とVolume/FR-PRJ-01.md) RunTests Debug は既知の FR-RHI-03 のメモリ増加 CHECK 以外 PASS（xUnit 362、FlaUI 12）。実際の Assets/ を開いた画面のスクリーンショットと大量ファイルでの固まりは未確認。 | 実装済み・未検証 |
| GUID と .meta | FR-PRJ-05 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](03_エディタの土台とVolume/FR-PRJ-05.md) RunTests Debug は PASS（doctest 514、xUnit 744）。WPF の F2 とドラッグの実機操作と、ランタイムが Profile の GUID を読む配線は未確認。 | 検証済み |
| ECS から RenderGraph への描画データ受け渡し | FR-ECS-04 | [20_ECS](../仕様書/基盤/20_ECS.md) | [作業の計画](03_エディタの土台とVolume/FR-ECS-04.md) RunTests Debug は PASS。test_sponza は基準画像と許容内。Release の --count-allocations は未実施（Debug の L1 で確保 0 を確認）。 | 検証済み |
| シーン全体送信と差分同期 | FR-EDT-14 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-14.md) RunTests Debug（UI は Sync）は PASS（doctest、xUnit 780、UI 4 件）。Release の digest は控え有りで 0.03 ms。C# 側の digest 時間と WPF の実機の同期は未測定。 | 検証済み |
| 時間の一時停止とコマ送り | FR-TIME-01 | [17_アニメーションと時刻](../仕様書/キャラクター/17_アニメーションと時刻.md) | [作業の計画](03_エディタの土台とVolume/FR-TIME-01.md) RESULT: FAIL は既知の FR-RHI-03 メモリ増加 CHECK 2 件のみ（それ以外は PASS）。 | 検証済み |
| 再生と停止 | FR-TIME-02 | [17_アニメーションと時刻](../仕様書/キャラクター/17_アニメーションと時刻.md) | [作業の計画](03_エディタの土台とVolume/FR-TIME-02.md) RunTests Debug（UI は PlayStop）は PASS（xUnit 794、UI 1 件）。再生中の描画フレームの参照とのぶつかりは未確認。 | 検証済み |
| 経過時間と Time Scale | FR-TIME-03 | [17_アニメーションと時刻](../仕様書/キャラクター/17_アニメーションと時刻.md) | [作業の計画](03_エディタの土台とVolume/FR-TIME-03.md) RESULT は FR-RHI-03 の既知のメモリ増加 CHECK 2 件のみ FAIL、ほかは PASS（doctest 328/330、C# 351）。 | 検証済み |
| Project の検索 | FR-PRJ-07 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](03_エディタの土台とVolume/FR-PRJ-07.md) RunTests Debug は PASS（xUnit 805）。検索欄の XAML の見た目と実機の操作は未確認。 | 検証済み |
| ファイル監視とホットリロード | FR-PRJ-03 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](03_エディタの土台とVolume/FR-PRJ-03.md) RunTests.bat Debug は RESULT: PASS。10 回の最大値は Profile 0.096 秒、テクスチャ 0.033 秒、シェーダ 0.161 秒。Profile の完了は SyncApplied(DocumentReload)、GuidTextureTable の使い手とヘッドレスのドキュメント監視は後続の要件で足す。 | 検証済み |
| 内蔵プリミティブ | FR-PLC-03 | [28_配置](../仕様書/エディタ/28_配置.md) | 描画データの取り出し（FR-ECS-04）のあと。[作業の計画](03_エディタの土台とVolume/FR-PLC-03.md) RESULT: PASS - L0, L1 and L2 image tests（Debug）。画像の候補は承認待ち。 | 検証済み |
| Rendering Debugger の登録の仕組み | FR-DBG-01 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](03_エディタの土台とVolume/FR-DBG-01.md) RunTests Debug: 受け入れ条件 1・2 は PASS。L1 doctest の FAIL は既知で揺れる FR-RHI-03 のメモリ増加の CHECK のみ。 | 検証済み |
| Display Stats | FR-DBG-02 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](03_エディタの土台とVolume/FR-DBG-02.md) RunTests.bat Debug は RESULT: PASS（UI は DisplayStats）。 | 検証済み |
| ランタイム画像の Scene View 表示 | FR-SV-01 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](03_エディタの土台とVolume/FR-SV-01.md) RESULT: PASS（Debug、UI は SceneView で絞った）。フロートした窓の実際のドラッグ、実際のドラッグ＆ドロップ、ブレークポイントでの固まりは最後の人の確認（L3）。Scene は文書で隠せないので、非表示→再表示はタブ切替で見る。 | 検証済み |
| シーンの保存と読み込み | FR-EDT-09 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | GUID と .meta（FR-PRJ-05）と、描画データの取り出し（FR-ECS-04）のあと。[作業の計画](03_エディタの土台とVolume/FR-EDT-09.md) RunTests.bat Debug は RESULT: PASS（受け入れ条件 1〜6 が PASS）。CaptureFrame の viewId は仮の 0（FR-SV-01 のあとにつなぎ直す）、Ctrl+N/O/S/Shift+S は MainWindow で直接つないだ（FR-EDT-07 が置き換える）ので、人の判断を待つ。 CaptureFrame の viewId を SCENE_VIEW_ID につないだ。RunTests.bat Debug（UI は Scene）は RESULT: PASS。Ctrl+N/O/S/Shift+S は FR-EDT-07（FR-SV-03 のあと）が置き換えるまで MainWindow で直接つないだまま。 | 検証済み |
| ビューポート内オーバーレイ表示 | FR-SV-02 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](03_エディタの土台とVolume/FR-SV-02.md) RunTests Debug（UI は絞り込み）PASS（3a1619c）。 | 検証済み |
| Scene View のカメラ操作 | FR-SV-03 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | `SetViewCamera`（D-EDT-21）はここで作り、FR-EDT-15 が使う。[作業の計画](03_エディタの土台とVolume/FR-SV-03.md) RunTests Debug（UI は絞り込み）PASS（4c96746）。 | 検証済み |
| クリック選択（ID バッファ） | FR-SV-04 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | アイコンをクリックで選ぶ部分は、ビューポート内の表示（FR-SV-02）のあとに足す。[作業の計画](03_エディタの土台とVolume/FR-SV-04.md) RunTests Debug（UI は絞り込み）PASS（d0c4e15）。 | 検証済み |
| 移動・回転・拡大ギズモ | FR-SV-05 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](03_エディタの土台とVolume/FR-SV-05.md) RESULT: PASS（Debug、UI は Gizmo、Picking、NoRealInput で絞った）。条件 2 の UI 自動化（GizmoUiTests）は未作成で、統合テストだけで判定した（UI テストのプロセスはランタイムに問い合わせられない）。 | 実装済み・未検証 |
| Gizmos メニューの表示切替 | FR-SV-06 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | Gizmos メニューの Volume の項目はここで足し、FR-SV-07 が見る（D-EDT-22）。[作業の計画](03_エディタの土台とVolume/FR-SV-06.md) RESULT: PASS（Debug、UI は SceneView で絞った。xUnit 985、SceneView の UI 28）。メニューの切り替えのスクリーンショットは未取得。 | 検証済み |
| Local Volume のギズモ | FR-SV-07 | [23_SceneView](../仕様書/エディタ/23_SceneView.md) | [作業の計画](03_エディタの土台とVolume/FR-SV-07.md) RESULT: PASS（Debug、UI は none。画像 test_volume_gizmo は決定的）。golden は候補のまま（承認は最後の人の確認）。 | 検証済み |
| Hierarchy のツリー表示と複数選択 | FR-HIE-01 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | 名前の部分一致だけの最小の検索をここで作り、検索の 100 ms もここで確かめる（D-PH-20）。[作業の計画](03_エディタの土台とVolume/FR-HIE-01.md) RESULT: PASS (Debug。xUnit 520、UI 16。HierarchyUiTests は Toggle パターンで全行を開く。約 5 分 40 秒)。 | 検証済み |
| Hierarchy のドラッグ＆ドロップ | FR-HIE-02 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | [作業の計画](03_エディタの土台とVolume/FR-HIE-02.md) RunTests Debug は PASS（xUnit 520、FlaUI 16）。Release と画面でのドラッグは未検証。 | 実装済み・未検証 |
| Hierarchy の作成メニュー | FR-HIE-03 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | [作業の計画](03_エディタの土台とVolume/FR-HIE-03.md) RunTests.bat Debug は RESULT: PASS（UI は CreateEntityIntegration）。NFR-05 の対象への追加は、その仕組みができたときに足す。 | 検証済み |
| リネーム・複製・削除 | FR-HIE-04 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | [作業の計画](03_エディタの土台とVolume/FR-HIE-04.md) RESULT: PASS（Debug、xUnit 686 件）。 | 検証済み |
| 非アクティブの灰色表示 | FR-HIE-05 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | [作業の計画](03_エディタの土台とVolume/FR-HIE-05.md) RESULT: PASS（Debug、xUnit 692 件）。灰色のスクリーンショットは未取得。 | 検証済み |
| Hierarchy の検索 | FR-HIE-06 | [24_Hierarchy](../仕様書/エディタ/24_Hierarchy.md) | FR-HIE-01 の最小の検索を広げる（D-PH-20、D-PH-17）。[作業の計画](03_エディタの土台とVolume/FR-HIE-06.md) RESULT: PASS（Debug、xUnit 714 件）。 | 検証済み |
| Hierarchy・Scene View・Inspector の選択共有 | FR-EDT-10 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-10.md) | 未着手 |
| 作成物の注視点への配置 | FR-PLC-01 | [28_配置](../仕様書/エディタ/28_配置.md) | 作成メニュー（FR-HIE-03）のあと。[作業の計画](03_エディタの土台とVolume/FR-PLC-01.md) RunTests.bat Debug（UI は Placement）は RESULT: PASS（PlacementServiceTests 9 件。xUnit 1052）。 | 検証済み |
| グリッドスナップ | FR-PLC-04 | [28_配置](../仕様書/エディタ/28_配置.md) | [作業の計画](03_エディタの土台とVolume/FR-PLC-04.md) RunTests.bat Debug（UI は SceneView）は RESULT: PASS（xUnit 1130、UI 29）。Ctrl でそろえるのは GizmoController の doctest で確かめた。実際の Scene View で Ctrl を押して動かす画面は最後の人の確認（L3）。 | 検証済み |
| 移動・回転・拡大の操作手段 | FR-PLC-05 | [28_配置](../仕様書/エディタ/28_配置.md) | [作業の計画](03_エディタの土台とVolume/FR-PLC-05.md) RunTests Debug（TransformEditUndo）で RESULT: PASS（2026-11-23）。 | 検証済み |
| ランタイム停止時の継続と再起動 | FR-EDT-15 | [21_通信と同期](../仕様書/エディタ/21_通信と同期.md) | 受け入れ条件の「起動し直すと同じ絵になる」の画像テストは、描画データの取り出し（FR-ECS-04）のあとに確かめる。カメラは FR-SV-03 で作る `SetViewCamera` で戻す（D-EDT-21）。[作業の計画](03_エディタの土台とVolume/FR-EDT-15.md) 受け入れ条件 1〜3 は RunTests.bat Debug（UI は Connection）が RESULT: PASS。条件 4（ギズモのドラッグ中の切断）は FR-SV-05 の GizmoSession が無いので未実装で、FR-SV-05 のあとに足す。待ち時間は暫定値。 受け入れ条件 4（ギズモの切断）も GizmoDisconnectTests で PASS。RunTests.bat Debug（UI は Connection）は RESULT: PASS（xUnit 1140、UI 8）。待ち時間は暫定値のまま、最後の人の確認で決める。 | 検証済み |
| アセット参照フィールドの割り当て | FR-INS-07 | [25_Inspector](../仕様書/エディタ/25_Inspector.md) | FR-INS-03 のアセット参照の型と、FR-INS-05 の Mesh Renderer の Materials の行の受け入れ条件も、ここで確かめる（D-PH-20）。[作業の計画](03_エディタの土台とVolume/FR-INS-07.md) RunTests.bat Debug（UI は Inspector）は RESULT: PASS（受け入れ条件 1〜3 の自動テスト部分が PASS）。実際のドラッグ＆ドロップは L3。Volume の Texture パラメータの GUID 参照化は、Volume Profile の値の形の変更（C++ の TextureParameter）が要るので未実施で、人の判断を待つ。 Volume の Texture パラメータを GUID 参照にした。RunTests.bat Debug（UI は Inspector｜Volume）は RESULT: PASS。実際のドラッグ＆ドロップは最後の人の確認（L3）。 | 検証済み |
| モデルのドラッグ配置 | FR-PLC-02 | [28_配置](../仕様書/エディタ/28_配置.md) | GUID と .meta（FR-PRJ-05）のあと。[作業の計画](03_エディタの土台とVolume/FR-PLC-02.md) RunTests.bat Debug（UI は Placement｜NoRealInput）は RESULT: PASS。Reverse-Z の誤差は 6.09E-006 m（近）〜3.49E-005 m（遠）で 1e-3 m は緩い側（最後の人の確認で決める）。実際のドラッグは L3。glTF の .meta の subAssets（fileID の表）を書く処理が無く、表の無いモデルはメッシュを置かずに警告する（FR-PRJ-05 の残り）。 | 検証済み |
| Project のドラッグ＆ドロップ | FR-PRJ-02 | [26_Project](../仕様書/エディタ/26_Project.md) | [作業の計画](03_エディタの土台とVolume/FR-PRJ-02.md) RunTests.bat Debug（UI は Project｜HierarchyDrop｜NoRealInput｜Placement）は RESULT: PASS。ドラッグを始める操作（DoDragDrop）は最後の人の確認（L3）。 | 検証済み |
| Unity 互換のショートカット | FR-EDT-07 | [22_エディタ共通](../仕様書/エディタ/22_エディタ共通.md) | [作業の計画](03_エディタの土台とVolume/FR-EDT-07.md) 受け入れ条件 3 の UI 自動化は環境の GPU ランタイム起動の問題で未実行（実機のフォーカスは L3）。 | 実装済み・未検証 |
| Render Graph Viewer | FR-DBG-04 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](03_エディタの土台とVolume/FR-DBG-04.md) RESULT: PASS - L0, L1, L2 UI automation and L2 image tests. Pending approval and SKIP are listed above. | 検証済み |
| Render Graph 情報のデバッガ連携 | FR-RG-06 | [11_RenderGraph](../仕様書/描画/11_RenderGraph.md) | [作業の計画](03_エディタの土台とVolume/FR-RG-06.md) RESULT: PASS - L0, L1, L2 UI automation and L2 image tests. Pending approval and SKIP are listed above. | 検証済み |
| GPU メモリ表示 | FR-DBG-05 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](03_エディタの土台とVolume/FR-DBG-05.md) RESULT: PASS（Debug）。パネルのスクリーンショットは未取得。 | 実装済み・未検証 |
| Volume デバッグパネル | FR-DBG-06 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](03_エディタの土台とVolume/FR-DBG-06.md) RESULT: PASS（Debug）。Scene View の候補は口だけ（FR-SV-01 で足す）。パラメータの表は 1 行 1 値の形。 | 検証済み |
| パスごとの GPU 時間 | FR-DBG-03 | [29_RenderingDebugger](../仕様書/エディタ/29_RenderingDebugger.md) | [作業の計画](03_エディタの土台とVolume/FR-DBG-03.md) RESULT: PASS（Debug）。L2 pass GPU timings は PASS（比 0.994）。窓の描画はまだ Render Graph を実行しないので、窓のパネルの時間の表は空。 | 検証済み |
| 値変更から Scene View 反映までの遅延 | NFR-10 | [41_非機能](../仕様書/品質/41_非機能.md) | [作業の計画](03_エディタの土台とVolume/NFR-10.md) RunTests.bat Debug（UI は Latency）は RESULT: PASS。遅れ N1-N0 の中央値は 0 フレーム（100 組。基準は 2 フレーム以内）。最後の人の確認は不要。 | 検証済み |
