# FR-GV-01 Game View

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§3.4、S-12、D-EDT-06、D-ENG-08、Q-VP-04、D-ENG-52）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4（MainCamera の Tag）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 画像テスト（D-TST-04 の画像テスト行）。

要件: メインカメラ（Tag が MainCamera のカメラ）の出力（ポストプロセス込み）、アスペクトと解像度の指定、Stats。Camera 欄は、メインカメラの名前を出すだけで、選べない。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/GameView/GameViewViewModel.cs` | `GameViewViewModel` | Camera 欄（メインカメラの名前。読み取りだけ）、Aspect（Free Aspect、16:9、16:10、4:3）、Res（1920x1080、1280x720）、Stats の切り替え（選択肢は Unity の Game View の既定に合わせる）。大きさと解像度の変更をランタイムに送る |
| Editor | `Editor/GameView/GameViewPanel.xaml(.cs)` | `GameViewPanel` | S-12 のツールバー（ビューの外の WPF。Q-VP-05）と、ランタイムの絵を出す領域。出し方は「ランタイム画像の Scene View 表示」（FR-SV-01）で決めたもの（Q-VP-07）を使い回す。属性で自己登録するパネル（D-EDT-09） |
| EditorLink | ビューの管理（D-ENG-52） | — | Game View 用のスワップチェーンを Scene View と別に持ち、同じフレームで両方描く（Q-VP-04）。Game View はメインカメラで描き、ポストプロセスを通す。メインカメラが 2 つ以上なら Hierarchy の順で最初のもの、無ければ黒地に「メインカメラがありません」と出す（Unity の「No cameras rendering」に当たる） |
| RenderPipeline（変更） | ビューごとの描画 | — | カメラと出力先をビューごとに受け取り、VolumeStack もカメラごとに持つ（[13_Volume](../../仕様書/描画/13_Volume.md) §3.2） |
| RenderPipeline | Stats の描画 | `StatsOverlay`（FR-SV-02） | ビューの中の Stats は Dear ImGui でランタイムが描く（D-EDT-06、D-ENG-08）。Scene View の Stats と同じものを使い回す |
| テストシーン | `test_pp_tonemapping`（FR-PP-01） | — | 受け入れ条件 1。Scene View のカメラと違う位置にメインカメラを置く |
| Tests | `Tests/Runtime.Tests/EditorLink/MainCameraTests.cpp` | — | メインカメラが 2 つ以上のときに最初のものを選ぶこと、無いときの扱い（CPU） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | エディタを通さず、ヘッドレス実行（FR-TST-01）で、Game View と同じ出力（メインカメラ、ポストプロセス込み、指定の解像度）を `--compare <候補>` で撮って比べる。メインカメラを Scene View のカメラと違う位置に置き、Scene View のカメラではないことを確かめる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （関連）メインカメラの選び方 | `MainCameraTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）エディタでの表示 | エディタで Game View を開き、メインカメラの出力と Stats が出ることを手で確かめ、スクリーンショットを残す（L3 の代わりにはしない） | スクリーンショット |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。仕様書 §1 の「先に要る機能」）
- ランタイム画像の Scene View 表示（FR-SV-01）、ビューポート内オーバーレイ表示（FR-SV-02）
- Inspector のヘッダ（FR-INS-01。Tag）、ドッキングとレイアウトの復元（FR-EDT-04）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Aspect と Res の選択肢は Unity の Game View の既定に合わせ、Aspect は Free Aspect、16:9、16:10、4:3、Res は 1920x1080、1280x720 から始める。
- 画像テストは、エディタを通さず、ヘッドレス実行でメインカメラの出力を指定の解像度で撮る。メインカメラは Scene View のカメラと違う位置に置く。シーンは `test_pp_tonemapping`（FR-PP-01）。
- メインカメラが無いときは黒地に「メインカメラがありません」と出す。2 つ以上のときは Hierarchy の順で最初のものを使う。
