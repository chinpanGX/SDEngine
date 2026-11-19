# 機能要件

| 項目 | 内容 |
|---|---|
| 版 | v0.5（2026-11-19） |
| 対象 | DX12 フォトリアル・レンダリングエンジン（Unity URP 風）＋ Unity 風エディタ（WPF） |
| 関連ファイル | [02_wireframes.md](02_wireframes.md)（画面ワイヤー）、[03_decisions.md](03_decisions.md)（確定事項）、[04_open_issues.md](04_open_issues.md)（未確定事項） |
| 元資料 | DX12_Engine_Plan.md v0.1（2026-11-18）、2026-11-19 のエディタ検討、同日のプロセス構成・ECS・デモの検討 |

## 0. 読み方

- **用語**: エディタは `Editor.exe`（WPF、C#）、ランタイムは `Runtime.exe`（C++ のエンジン本体）。2 つは別プロセスで動く（D-EDT-05）。「エンジン」と書いた所は、ランタイムのこと。ECS の要件は §21、デモ・時間・時刻・アニメーションの要件は §22。
- **ID**: 機能要件は `FR-<領域>-<番号>`、非機能要件は `NFR-<番号>`。番号は振り直さない（欠番は作ってよい）。
- **時期**: `P1（M2）` は Phase 1 のそのマイルストーンで作るもの、`M3` などは Phase 2 以降のマイルストーン、`未定` は作るが時期が決まっていないもの。作らないものは §20。
- **受け入れ条件**: どのテストで「できた」と判断するか。検証レベル（L0〜L3）と許容値は 03_decisions.md の D-TST を参照。
- **画面**: 02_wireframes.md の画面 ID（`S-xx`）。
- 範囲と方針は 03_decisions.md が正。受け入れ条件や項目の細目には、この版で補ったものがある。細目で決めかねているものは 04_open_issues.md に置いた。

## 1. フェーズとマイルストーン

| フェーズ | マイルストーン | ゴール |
|---|---|---|
| Phase 1 | M0 → M1 → M2 → M4-01 → M4-02 | Hierarchy・Inspector・Scene View が動き、Global Volume のオーバーライドを追加・編集・保存できる。Rendering Debugger で、パスごとの GPU 時間・Render Graph・Volume のブレンド結果を確認できる |
| Phase 2 | M3 → M3.5 → M4-03〜M4-06 → M5 | フォトリアルの土台（PBR・影・空）、セルルックのキャラクター、ポストプロセス、TAA と画面空間エフェクト。1 日の経過デモ v1（FR-DEMO-01） |
| Phase 3 | M6 | Surface Cache GI。デモ v2（FR-DEMO-02） |
| Phase 4 | M7 | アップスケーラと性能 |

| マイルストーン | 名前 | 主な内容 |
|---|---|---|
| M0 | 画面クリアと三角形 | 最初のゴール（FR-RHI-01、02） |
| M1 | RHI と描画基盤 | フレームリソース、ヘッドレスの画像テスト、bindless、シェーダのホットリロード、RenderGraph v1、glTF |
| M2 | Unity 風エディタ（WPF） | エディタの土台とランタイムとの通信、ECS、時間と再生、Hierarchy、Inspector、Scene View、保存と Project / Console、配置、Rendering Debugger v1 |
| M3 | PBR ライティング | GBuffer と BRDF、クラスタードライト、影、空と IBL、時刻で動く太陽、暫定トーンマップ（PBR Neutral）、Material / Lighting のデバッグ表示 |
| M3.5 | セルルック・スキニング・アニメーション | VRM の読み込み、MToon、アウトライン、スキニング、アニメーション再生、トゥーン用のデバッグパネル |
| M4 | Volume とポストプロセス v1 | Volume のコアと Inspector（M4-01・M4-02 は Phase 1）、PP の骨格、Bloom ほか、Exposure、グレーディング、Game View |
| M5 | TAA・画面空間エフェクト・最新トーンマップ | TAA、DoF / Motion Blur / Panini、レンズフレア、GTAO / SSR、ACES 2.0 / AgX / HDR 出力 |
| M6 | Surface Cache GI | DXR 基盤、パストレーサ、SCGI v1 / v2、Lighting ウィンドウ、GI のデバッグ表示 |
| M7 | 仕上げ | アップスケーラ、Async Compute / Enhanced Barriers / SER |

## 2. 描画基盤（RHI）

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-RHI-01 | Win32 ウィンドウ、D3D12 のデバイスとスワップチェーンを作り、画面をクリアする。Agility SDK 1.620.x を使い、Debug Layer を有効にできる | P1（M0） | クリア色が出る。Debug Layer のエラーと警告が 0。起動ログに SDK バージョン 620 が出る |
| FR-RHI-02 | ルートシグネチャ、PSO、DXC でのコンパイルを使って三角形を描く | P1（M0） | 三角形が出る。スクリーンショットを最初の golden として保存する |
| FR-RHI-03 | フレームリソース（2〜3 フレーム・イン・フライト）、フェンス、コマンドアロケータのプール、アップロード用のリングバッファ、D3D12MA によるメモリ確保 | P1（M1） | 1000 フレーム連続で動かしてもメモリが増えない。Debug Layer のエラーが 0 |
| FR-RHI-04 | SM 6.6 の bindless（`ResourceDescriptorHeap`）、バッファとテクスチャの API、DirectXTex による DDS / PNG の読み込み | P1（M1） | テクスチャ付き四角形の画像テスト |
| FR-RHI-05 | シェーダシステム: DXC をライブラリとして組み込み、`#include`、ホットリロード、PSO キャッシュ | P1（M1） | 保存から 1 秒以内に反映される。コンパイルエラーがログに出る（M2 以降は Console にも出る） |
| FR-RHI-06 | glTF のメッシュとマテリアル、カメラ、深度、簡易ライティング | P1（M1） | Sponza の画像テスト |

## 3. RenderGraph

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-RG-01 | パスを `AddPass(name, setup, execute)` で登録し、setup で `Read` / `Write` / `Create` を宣言する | P1（M1） | 3 パス構成の画像テストが一致する |
| FR-RG-02 | 宣言から実行順とリソースバリアを自動で決める（まず従来の `ResourceBarrier`） | P1（M1） | Debug Layer のバリアの警告が 0 |
| FR-RG-03 | 最終出力に寄与しないパスは実行しない（カリング） | P1（M1） | 出力を使わないダミーパスが実行されないことを CPU テストで確かめる |
| FR-RG-04 | トランジェントリソースを Placed Resource でエイリアスし、寿命が重ならないリソースどうしでメモリを共有する | P1（M1） | 割り当てが寿命と矛盾しないことを CPU テストで確かめる。画像テストが一致する |
| FR-RG-05 | 全パスに PIX マーカーとタイムスタンプを入れる | P1（M1） | PIX でパス名が見える。パスごとの GPU 時間が取れる |
| FR-RG-06 | グラフの情報（パス、リソース、アクセスの種類、生存区間、カリングの有無、キュー）を Rendering Debugger に渡す | P1（M2） | Render Graph Viewer（S-07）に表示される。出力内容を CPU テストで確かめる |
| FR-RG-07 | Enhanced Barriers に切り替える | M7 | 画像テストが一致する。PIX で前後を記録する |
| FR-RG-08 | Async Compute のキューにパスを振り分ける（SCGI、GTAO） | M7 | 画像テストが一致する。PIX で前後を記録する |

## 4. 描画（ライティング・マテリアル・空）

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-RND-01 | Depth Prepass、GBuffer（D-RND-02）、Lit マテリアル、BRDF（D-RND-03）、Deferred Lighting の骨格（Shadows / PunctualLights / IBL / GI はスタブ）、モーションベクトル | M3 | ホワイトファーネステスト。画像テスト |
| FR-RND-02 | 物理カメラによる固定露出と、暫定トーンマップとしての Khronos PBR Neutral | M3 | PBR Neutral が公式サンプル実装と一致する（≤ 2/255） |
| FR-RND-03 | クラスタードライトカリング（16×9×24）、Point / Spot ライト、Forward+ の透明パス（Premultiplied Alpha） | M3 | 1024 灯シーンの画像テスト |
| FR-RND-04 | 影: CSM 4 分割（テクセルスナップで安定化）、Point / Spot のシャドウアトラス、PCF 5×5 | M3 | 影のテストシーンの画像テスト |
| FR-RND-05 | 空と環境光: Hillaire 2020 の大気散乱、環境キューブの再生成（太陽が動いたときだけ）、鏡面プリフィルタ、SH9、DFG LUT、Reflection Probe（Box Projection）、Physically Based Sky オーバーライド | M3 | 太陽高度 3 パターンの画像テスト。SH9 が CPU 参照実装と一致する |
| FR-RND-06 | ジッタと TAA（YCoCg の近傍クリップ、履歴の再投影） | M5 | 静止カメラの時間安定性テスト、画像テスト |
| FR-RND-07 | Hi-Z、GTAO、SSR（Screen Space Ambient Occlusion / Screen Space Reflection オーバーライド） | M5 | 画像テスト |
| FR-RND-08 | アップスケーラ（自前 TAAU → FSR / DLSS / XeSS を優先順位リストで選ぶ） | M7 | 画像テストと性能の計測 |
| FR-RND-09 | 任意項目: PCSS、Contact Shadows、Burley 拡散 | 未定 | — |

## 5. Volume フレームワーク

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-VOL-01 | Volume のコア: パラメータ型一式（D-VOL-02）、VolumeComponent の自己登録、VolumeProfile、VolumeManager と VolumeStack、ブレンド（D-VOL-03）、Default Profile、`Volume` コンポーネント（Global / Local、Box / Sphere） | P1（M4-01） | CPU テスト: Global と Local の重なり、priority、weight、blendDistance、override の有無（誤差 ≤ 1e-5） |
| FR-VOL-02 | Profile の保存と読み込み（JSON、D-VOL-07） | P1（M4-02） | 編集 → 保存 → 読み込みの往復で差分がない |
| FR-VOL-03 | テスト用のダミーオーバーライド 2 種 | P1（M4-02） | Add Override に出て、編集と保存ができる |
| FR-VOL-04 | 効果が 0 のコンポーネント（`IsActive()` が false）は、そのパスごと飛ばす | M4-03 | 該当パスが RenderGraph に入らないことを確かめる |

Volume の Inspector は FR-INS-06、Volume のデバッグ表示は FR-DBG-06。

## 6. ポストプロセス

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-PP-01 | PP パイプラインの骨格（PostProcessPass、Uber / Final、効果ごとのスタブ）、LUT ビルダー（D-PP-02）、Tonemapping（全モードの enum を持ち、Neutral / ACES / PBR Neutral を実装）、Color Adjustments、White Balance、ディザ | M4-03 | GPU で焼いた LUT が CPU 参照実装と一致する（≤ 2/255）。画像テスト |
| FR-PP-02 | Bloom、Vignette、Chromatic Aberration、Lens Distortion、Film Grain | M4-04 | 効果ごとの画像テスト |
| FR-PP-03 | Exposure（Fixed / Automatic Histogram / Physical Camera）。プリエクスポージャとしてライティングにも反映する | M4-05 | 明るいシーンと暗いシーンで、読み戻した EV が期待値に収束する |
| FR-PP-04 | Channel Mixer、Lift Gamma Gain、Shadows Midtones Highlights、Split Toning、Color Curves、Color Lookup | M4-06 | LUT が CPU 参照実装と一致する |
| FR-PP-05 | Depth of Field（Gaussian / Bokeh）、Motion Blur、Panini Projection | M5 | 画像テスト |
| FR-PP-06 | Screen Space Lens Flare | M5 | 画像テスト |
| FR-PP-07 | ACES 2.0（OCIO でベイクした LUT）、AgX、HDR10（PQ）/ scRGB 出力（Paper White、Max Nits） | M5 | ACES 2.0 が OCIO の出力と一致する（≤ 2/255） |
| FR-PP-08 | パラメータ名と実行順を Unity / URP と同じにする（D-CNV-06、D-PP-01） | M4〜M5 | レビューで確かめる |

## 7. Surface Cache GI

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-GI-01 | DXR 基盤: BLAS / TLAS の構築と更新、ジオメトリとマテリアルの bindless 参照、RayQuery による影 | M6 | RT の影とシャドウマップの影の差が許容値内 |
| FR-GI-02 | リファレンス・パストレーサ（プログレッシブ、間接拡散だけを出すモード付き） | M6 | Cornell Box と Sponza の 4096 spp の正解画像を保存する |
| FR-GI-03 | SCGI v1: キャッシュ本体（キーとハッシュ、Allocate / Schedule / Trace / Evict、無限バウンス、Distance Fallback）、Surface Cache Global Illumination オーバーライド、RenderFeature | M6 | CPU テスト（キーとハッシュ）。読み戻しテスト（赤い壁の近くの床パッチの R/G ≥ 1.2） |
| FR-GI-04 | SCGI v2: Resolve（補間、À-Trous、時間累積、アップサンプル）、ライティングへの合成、Quality プリセット | M6 | パストレーサとの相対平均誤差 ≤ 15%。時間安定性 ≤ 2% |
| FR-GI-05 | オーバーライドの項目: State、Intensity、Quality、Size、Distance Fallback、Sample Count、Warm-up Sample Multiplier、Temporal Smoothing、拡張として Patch Budget | M6 | Inspector に出て、ブレンドされる |
| FR-GI-06 | スキニングしたメッシュの BLAS を、ポーズが変わったときに更新する | M6 | ポーズを変えたあと、RT の影が新しいポーズに追従する |
| FR-GI-07 | SER（SM 6.9）によるトレースの並べ替えと Async Compute | M7 | PIX で前後を記録する |
| FR-GI-08 | （ストレッチ）DXR 非対応 GPU 向けの compute フォールバック、Lumen 風カード方式の調査 | M6（ストレッチ） | 調査メモと試作 |

GI のデバッグ表示は FR-DBG-11、Lighting ウィンドウは FR-LGT。

## 8. セルルック（MToon）とスキニング

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-TOON-01 | VRM 1.0 を読み込む（glTF 2.0 ＋ `VRMC_vrm` ＋ `VRMC_materials_mtoon`）。Project に VRM のアセットとして並ぶ | M3.5 | CPU テスト: MToon の全項目が読め、書かれていない項目は仕様の既定値になる | S-06 |
| FR-TOON-02 | MToon のシェーディング: Lit / Shade の色とテクスチャ、Shading Shift / Shading Toony、影の受け、GI Equalization、Emission、Normal Map、MatCap と Parametric Rim、Rim Lighting Mix | M3.5 | 画像テスト。UniVRM（URP の MToon10）と同じ条件で見比べる（L3） | — |
| FR-TOON-03 | 描画経路: トゥーンの物体は Deferred Lighting の後に Forward+（クラスタのライトリストと影）で描く。アルファは glTF の alphaMode（OPAQUE / MASK / BLEND）と transparentWithZWrite に従う | M3.5 | 不透明・カットアウト・半透明の画像テスト | — |
| FR-TOON-04 | アウトライン: 裏面を法線方向に膨らませる追加パス。outlineWidthMode（none / worldCoordinates / screenCoordinates）、幅テクスチャ（G チャンネル）、色、Lighting Mix | M3.5 | 幅モードごとの画像テスト | — |
| FR-TOON-05 | スキニング: glTF の skin（joints、inverseBindMatrices、JOINTS_0 / WEIGHTS_0）を読む。ボーンはエンティティとして Hierarchy に並ぶ。ポーズが変わったときだけコンピュートシェーダーで変形し、その頂点バッファを全パスで使う。逆バインド行列にも Z 反転をかける（D-CNV-01） | M3.5 | GPU の変形結果を読み戻して CPU 参照実装と一致する。ポーズを付けたモデルの画像テスト | S-11 |
| FR-TOON-06 | ポーズの編集と保存: Hierarchy でボーンを選び、回転ギズモでポーズを付ける。ポーズはシーンと一緒に保存される | M3.5 | 保存 → 読み込みでポーズが一致する。Undo できる | S-11 |
| FR-TOON-07 | MToon マテリアルの Inspector | M3.5 | S-11 と同じ見た目（L3） | S-11 |

トゥーン用のデバッグパネルは FR-DBG-09。アニメーション再生は §22（FR-ANIM）。

## 9. エディタ共通

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-EDT-01 | エディタ（Editor.exe、WPF）とランタイム（Runtime.exe、C++）は別プロセスで動き、TCP/IP のメッセージ（コマンド・イベント・問い合わせ）だけでやり取りする（D-EDT-04、D-EDT-05） | P1（M2） | メッセージの往復を C# と C++ の単体テストで確かめる | — |
| FR-EDT-02 | ランタイムは型情報（コンポーネントの型、フィールド、Range / Min / Header / Tooltip / HideInInspector / HDR などのメタ情報、enum の値）を書き出し、エディタはそれを読んで Inspector とデータの形を決める（Q-EDT-11） | P1（M2） | Reflection の列挙の CPU テスト。型情報から Inspector の ViewModel を作る C# テスト | — |
| FR-EDT-03 | エディタは編集の結果（プロパティの変更、エンティティやコンポーネントの追加と削除、親子関係、選択）をランタイムに送る。ランタイムはログ、統計、ピッキングの結果、ギズモの操作をエディタに返す | P1（M2） | 送受信を C# と C++ の単体テストで確かめる | — |
| FR-EDT-04 | ドッキング（AvalonDock）と既定レイアウト。終了時の配置を次の起動時に復元する | P1（M2） | 既定レイアウトが S-01 と同じ配置。配置の保存と復元の往復テスト | S-01 |
| FR-EDT-05 | メニューバー（File / Edit / Assets / GameObject / Component / Window / Help）、ツールバー（Hand / Move / Rotate / Scale、Pivot / Center、Global / Local、Layers）、ステータスバー（最新のログ、ランタイムの接続状態、CPU / GPU 時間、Debug Layer の状態） | P1（M2） | メニューとボタンがコマンドにつながっていることを ViewModel テストで確かめる | S-01 |
| FR-EDT-06 | Unity 風のダークテーマ（D-EDT-08） | P1（M2） | 目視（L3） | S-01 |
| FR-EDT-07 | Unity と同じショートカット: Q / W / E / R（ツール）、F（フォーカス）、F2（リネーム）、Ctrl+D（複製）、Delete、Ctrl+Z / Ctrl+Y（Undo / Redo）、Ctrl+S（保存）。ビューポートにフォーカスがあっても効く | P1（M2） | ViewModel テスト。ビューポートにフォーカスがある状態は L3 で確かめる | — |
| FR-EDT-08 | すべての編集操作を Undo / Redo できる。スライダーやギズモのドラッグは 1 回の Undo にまとめる | P1（M2） | コマンド単位の C# テスト（Undo / Redo の往復） | — |
| FR-EDT-09 | シーンの保存と読み込み（JSON、GUID と .meta）、未保存マーク（*）、終了時の保存確認 | P1（M2） | 保存 → 読み込みの往復で差分がない。エディタが保存したシーンをランタイムが単体で読み、同じ絵になる | S-01 |
| FR-EDT-10 | 選択を共有する: Hierarchy・Scene View・Inspector が同じ選択を見る | P1（M2） | ViewModel テスト | S-01 |
| FR-EDT-11 | パネル・CustomEditor・PropertyDrawer を C# の属性で登録できる。エンジン側の VolumeComponent・RenderFeature・デバッグパネルは C++ のマクロで登録できる | P1（M2） | 新しいパネルを足すタスクで、既存ファイルの変更が 0 | — |
| FR-EDT-12 | エンジンのログとシェーダのコンパイルエラーを Console とステータスバーに出す | P1（M2） | ログの転送を単体テストで確かめる | S-06 |
| FR-EDT-13 | 接続の管理: エディタは起動時にランタイムを起動してつなぐ。接続状態（Connected / Connecting / Stopped）をステータスバーに出す | P1（M2） | 接続状態の ViewModel テスト | S-01、S-15 |
| FR-EDT-14 | 同期: つないだ直後にシーン全体を送り、以後は変更だけを送る | P1（M2） | 全体を送った結果と、変更を順に送った結果で、ランタイムのワールドが一致する（CPU テスト） | — |
| FR-EDT-15 | ランタイムが落ちてもエディタは動き続け、編集中のデータを失わない。Scene View に停止を表示し、ボタンでランタイムを起動し直してシーン全体を送り直す | P1（M2） | ランタイムを強制終了しても編集内容が残り、起動し直すと同じ絵になる（画像テスト） | S-15 |
| FR-EDT-16 | つないだ直後に、メッセージの版と型情報のハッシュを比べる。合わなければつながず、理由を表示する | P1（M2） | 版が違う相手を断る単体テスト | S-15 |

## 10. Scene View

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-SV-01 | ランタイムが描いた絵を Scene View の中に出す（出し方は Q-VP-07）。エディタはパネルの大きさとモニタの DPI をランタイムに伝え、ランタイムはそれに合わせてスワップチェーンを作り直す | P1（M2） | リサイズを繰り返しても Debug Layer のエラーが 0 | S-01、S-05 |
| FR-SV-02 | ビューポート内の表示はエンジンが描く（Dear ImGui / ImGuizmo）: Stats（FPS、CPU / GPU 時間）、グリッド、ライト・カメラ・Volume のアイコン、選択アウトライン | P1（M2） | オーバーレイ込みの画像テスト（固定サイズ） | S-05 |
| FR-SV-03 | カメラ操作: 右ドラッグ ＋ WASD（Q / E で上下）、Alt ＋ 左ドラッグで回転、中ボタンでパン、ホイールでズーム、F で選択物にフォーカス。カメラ速度を変えられる | P1（M2） | 目視（L3） | S-05 |
| FR-SV-04 | クリック選択（ID バッファ）。Ctrl / Shift で追加選択。アイコンもクリックで選べる | P1（M2） | 指定した画素で期待するエンティティが選ばれるテスト | S-05 |
| FR-SV-05 | 移動・回転・拡大ギズモ（Local / Global、Pivot / Center）。1 回のドラッグが 1 回の Undo | P1（M2） | ギズモで動かして Undo できる | S-05 |
| FR-SV-06 | Gizmos メニューでグリッドとアイコンの表示を切り替える | P1（M2） | ViewModel テスト | S-05 |
| FR-SV-07 | Local Volume の形状とブレンド距離のギズモ | P1（M4-02） | 画像テスト | S-05 |
| FR-SV-08 | 描画モードの切替（Shaded / Wireframe / Shaded Wireframe）と、デバッグ表示（Rendering Debugger の Material / Lighting パネルと同じ項目） | M3 | モードごとの画像テスト | S-05 |

## 11. Hierarchy

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-HIE-01 | シーンのツリー表示（シーン名と未保存マーク）、Ctrl / Shift の複数選択。大きな階層でも重くならない（仮想化） | P1（M2） | ViewModel テスト。Sponza や VRM のボーンを含むシーンで操作できる（L3） | S-01 |
| FR-HIE-02 | ドラッグ＆ドロップで親子関係と並び順を変える | P1（M2） | Undo できる（コマンドの C# テスト） | S-01 |
| FR-HIE-03 | 作成メニュー（右クリックと GameObject メニュー）: Create Empty、3D Object（Cube / Sphere / Plane）、Light（Directional / Point / Spot）、Camera、Volume（Global / Box / Sphere） | P1（M2） | 作成を Undo できる | S-04 |
| FR-HIE-04 | リネーム（F2・ダブルクリック）、複製（Ctrl+D）、削除（Delete） | P1（M2） | Undo できる | S-04 |
| FR-HIE-05 | 非アクティブのエンティティを灰色で表示する | P1（M2） | ViewModel テスト | S-01 |
| FR-HIE-06 | 検索: 検索ボックスに入れた文字を名前に含むエンティティだけを一覧に出す。`t:Light` のように書くと、コンポーネントの種類で絞り込む。検索を消すと、選択したエンティティの位置までツリーを開く（D-SCOPE-12） | P1（M2） | 絞り込み結果の ViewModel テスト（名前、種類、両方） | S-01 |

## 12. Inspector

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-INS-01 | ヘッダ: Active、名前、Static、Tag、Layer | P1（M2） | ViewModel テスト | S-02、S-03 |
| FR-INS-02 | コンポーネントごとの折りたたみヘッダ（有効チェック、ヘルプ、⋮ メニューの Reset / Remove）と、2 列のプロパティ行 | P1（M2） | ViewModel テスト | S-03 |
| FR-INS-03 | 型情報からの自動表示: int / float / bool / enum / Vector2〜4 / Color（HDR）/ 文字列 / アセット参照。Range / Min / Header / Tooltip / HideInInspector に対応する | P1（M2） | 型ごとに作られる ViewModel のテスト | S-03 |
| FR-INS-04 | Add Component（検索とカテゴリ付き。追加済みは灰色） | P1（M2） | 追加を Undo できる | S-03 |
| FR-INS-05 | Transform、Light、Camera、Mesh Renderer の表示 | P1（M2） | Transform / Light / Camera を編集して Undo できる。S-03 と同じ見た目（L3） | S-03 |
| FR-INS-06 | Volume の Inspector: Mode / Weight / Priority / Profile（New / Clone）、オーバーライドの一覧、ALL / NONE、行ごとの override チェック（外れた行は灰色で編集不可）、⋮ メニューの Reset / Remove、Add Override（検索とカテゴリ付き。追加済みは灰色）。Profile の変更はアセットに保存する | P1（M4-02） | S-02 と同じ見た目（L3）。編集 → 保存 → 読み込みの往復 | S-02 |
| FR-INS-07 | アセット参照のフィールドは、ドラッグ＆ドロップと選択リストのどちらでも割り当てられる | P1（M2） | ViewModel テスト | S-02 |
| FR-INS-08 | Material（Lit）の Inspector。Project でマテリアルを選んだときにも出す | M3 | S-09 と同じ見た目（L3） | S-09 |
| FR-INS-09 | Render Pipeline Asset の Inspector | M3 | S-10 と同じ見た目（L3） | S-10 |
| FR-INS-10 | カーブエディタ（Color Curves 用） | M4-06 | カーブの編集と保存の往復 | — |

MToon マテリアルの Inspector は FR-TOON-07。

## 13. Project とアセット

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-PRJ-01 | フォルダツリーとアセット一覧（種類ごとのアイコン付き）、パンくず | P1（M2） | ViewModel テスト | S-06 |
| FR-PRJ-02 | ドラッグ＆ドロップ: Scene View に置く（FR-PLC-02）、Hierarchy に置く、Inspector のアセットフィールドに割り当てる | P1（M2） | Undo できる | S-04、S-06 |
| FR-PRJ-03 | ファイル監視: 外部での追加・変更・削除を自動で反映する。シェーダ・Profile・テクスチャはホットリロードする | P1（M2） | ファイルを書き換えて 1 秒以内に反映される | S-06 |
| FR-PRJ-04 | アセットの新規作成（右クリック > Create）: Scene、Volume Profile、Material | P1（M2） | 作った直後に Inspector で編集できる | S-06 |
| FR-PRJ-05 | GUID と `.meta`（サイドカー）。対象は Scene、VolumeProfile、Material、RenderPipelineAsset、テクスチャ、メッシュ（glTF）、VRM（M3.5） | P1（M2） | 移動やリネームのあとも GUID が変わらない（CPU テスト） | — |
| FR-PRJ-06 | インポータ: glTF（cgltf。読み込み時に Z と巻き順を反転）、テクスチャ（DirectXTex。DDS / PNG） | P1（M1〜M2） | Sponza の画像テスト | — |
| FR-PRJ-07 | 検索: 検索ボックスに入れた文字を名前に含むアセットを、フォルダをまたいで一覧に出す。`t:Material` のように書くと、アセットの種類で絞り込む（D-SCOPE-12） | P1（M2） | 絞り込み結果の ViewModel テスト（名前、種類、両方） | S-06 |

## 14. Console

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-CON-01 | ログの一覧、Info / Warning / Error の絞り込みと件数、Collapse、Clear、選んだログの詳細表示 | P1（M2） | ViewModel テスト | S-06 |

## 15. ゲームオブジェクトの配置

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-PLC-01 | メニューから作ったものは Scene View の注視点に置く | P1（M2） | 作成位置の CPU テスト | S-04 |
| FR-PLC-02 | Project から Scene View にドラッグしたモデルは、カーソルの下の面に置く（深度から位置を求める）。何も無い所では注視点までの距離に置く。glTF のノード階層はエンティティの親子になる | P1（M2） | 既知のシーンで、期待する座標に置かれるテスト | S-04 |
| FR-PLC-03 | プリミティブ（Cube / Sphere / Plane）をエンジンに内蔵する | P1（M2） | 画像テスト | S-04 |
| FR-PLC-04 | グリッドスナップ（Ctrl を押しながらドラッグ。ImGuizmo の機能を使う） | P1（M2） | スナップ後の値が刻みの倍数になる | S-05 |
| FR-PLC-05 | 移動・回転・拡大は、ギズモ（FR-SV-05）、Inspector の Transform への数値入力、Ctrl+D の複製で行う | P1（M2） | Undo できる | S-03、S-05 |

## 16. Rendering Debugger

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-DBG-01 | 仕組み: パネル（タブ）とウィジェットを C++ から登録し、WPF が登録内容から画面を組み立てる。ウィジェットの変更はコマンドでエンジンに返す | P1（M2） | 新しいパネルを足すときに既存ファイルの変更が 0。登録内容から作られる ViewModel のテスト | S-07 |
| FR-DBG-02 | Display Stats: FPS、CPU / GPU のフレーム時間とその履歴 | P1（M2） | 値の取得の単体テスト。表示は L3 | S-07 |
| FR-DBG-03 | パスごとの GPU 時間（タイムスタンプ、60 フレームの平均） | P1（M2） | 全パスの時間が出て、合計がフレームの GPU 時間とおおむね一致する | S-07 |
| FR-DBG-04 | Render Graph Viewer: リソースとパスの表、読み書きの種類（R / W / RW）、生存区間、カリングされたパスの表示切替、パスの絞り込み、選んだパスの詳細（種類、読み書き、キュー）。Live / Paused を切り替えられる | P1（M2） | FR-RG-06 の出力と表示が一致する | S-07 |
| FR-DBG-05 | GPU メモリ: D3D12MA の使用量と予算、エイリアスで減った量 | P1（M2） | 値が D3D12MA の統計と一致する | S-07 |
| FR-DBG-06 | Volume パネル: カメラを選ぶと、影響している Volume（Mode、Priority、Weight、影響度）と、コンポーネントのパラメータごとに各 Volume の値と最終値を出す | P1（M4-02） | 表示の値が VolumeManager の CPU テストの期待値と一致する | S-08 |
| FR-DBG-07 | Material / Lighting のデバッグ表示（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割など） | M3 | 表示ごとの画像テスト | S-07 |
| FR-DBG-08 | PIX キャプチャボタン（次のフレームをキャプチャする） | M3 | キャプチャファイルが作られる | S-07 |
| FR-DBG-09 | トゥーン用パネル（シェーディングの段階、アウトラインだけの表示など） | M3.5 | 表示ごとの画像テスト | S-07 |
| FR-DBG-10 | 露出のヒストグラム（M4-05）、モーションベクトル、TAA の確認用の表示（M5） | M4〜M5 | 表示ごとの画像テスト | S-07 |
| FR-DBG-11 | GI パネル: GI Only、Cell Index、Sample Count、Patch Age、Hash Occupancy（グラフ）、レイの可視化 | M6 | 表示ごとの画像テスト | S-14 |

## 17. Lighting ウィンドウ、Game View、時間の操作

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-LGT-01 | Lighting ウィンドウの Environment: Sky の種類、Sun Source、Environment Intensity、Reflection Intensity | M6 | S-13 と同じ見た目（L3） | S-13 |
| FR-LGT-02 | Realtime GI（Surface Cache）: Renderer Feature の状態、Hash Occupancy、パッチ数、パスの時間、Reset Cache、Rendering Debugger を開くボタン | M6 | 表示の値が Rendering Debugger と一致する | S-13 |
| FR-LGT-03 | Active Override: ブレンド後の SCGI の値と、どの Volume から来たか。Inspector で編集するボタン。ベイクの機能は持たない | M6 | 表示の値が VolumeStack と一致する | S-13 |
| FR-GV-01 | Game View: メインカメラの出力（ポストプロセス込み）、アスペクトと解像度の指定、Stats | M4 | 画像テスト | S-12 |
| FR-TIME-01 | 時間の一時停止とコマ送り（TAA、自動露出、SCGI の時間累積の確認にも使う）。ツールバーに再生（FR-TIME-02）と並べて置く | P1（M2） | コマ送りで 1 フレームだけ進む | S-01 |

## 18. 検証のための機能

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-TST-01 | ヘッドレス実行（`Runtime.exe --scene --frames --capture`。エディタ無しで動く）、画像比較の CLI（平均絶対誤差・最大誤差、任意で NVIDIA FLIP）、`Tests/RunTests.bat` が L0〜L2 をまとめて実行して 1 つのテキストに結果を出す | P1（M1） | M0 の三角形を CLI 1 回で合否判定できる |
| FR-TST-02 | C++ の単体テスト（doctest） | P1（M1） | RunTests.bat から実行される |
| FR-TST-03 | C# の単体テスト（ViewModel とコマンド）を RunTests.bat から実行する | P1（M2） | RunTests.bat の結果に含まれる |
| FR-TST-04 | テストシーン: D-TST-05 の一覧に加え、`test_placement`（M2）、`test_toon`（M3.5）、`test_skinning_pose`（M3.5）、`test_time_of_day`（M3）、`test_animation_pose`（M3.5） | 各マイルストーン | シーンごとに golden がある |
| FR-TST-05 | 許容値と golden の変更履歴を残す（D-TST-04） | 常に | 変更履歴の表に記録がある |

## 19. 非機能要件

| ID | 要件 |
|---|---|
| NFR-01 | 動作環境は Windows 11 と DXR Tier 1.1 対応 GPU |
| NFR-02 | 毎タスク、Debug Layer のエラーを 0 にする（L0） |
| NFR-03 | 画像テストは同じマシンで決定的に動く。GPU やドライバが変わったら golden を作り直して記録する |
| NFR-04 | 機能は自己登録で足し、既存ファイルの変更を最小にする |
| NFR-05 | エディタでの編集はすべて Undo できる |
| NFR-06 | ツールの呼び出し 1 回（RunTests.bat）で L0〜L2 の検証が終わる |
| NFR-07 | 性能目標は未定（Q-RND-01） |
| NFR-08 | 権利: Unity のアイコンやフォントは使わない。3D モデルは利用条件を確かめたものだけを使う |
| NFR-09 | ランタイムが落ちても、エディタと編集中のデータは失われない（D-EDT-15） |
| NFR-10 | 同じ PC では、値を変えてから Scene View に出るまでの遅れを感じさせない（目安は Q-EDT-18） |

## 20. 時期未定のものと作らないもの

時期未定（作るが時期は未定。いつ入れるかは 04_open_issues.md の §9）:

- 別 PC のランタイムへの接続（D-EDT-05）
- 月と星、緯度と季節に合わせた太陽の軌道

作らない:

- ゲームロジック用のスクリプト（MonoBehaviour のようなもの。再生は、ECS のシステムを動かすだけの簡易なもの。FR-TIME-02）
- 地形、ペイントや散布による大量配置、Prefab、複数シーンの同時編集、ショートカットの変更、プラグイン、UI の多言語化（D-SCOPE-10）
- スクリプトでのエディタ操作、ゲーム機などの実機への接続
- 複数選択での同時編集、Inspector のロック、サムネイル、自動保存、レイアウトの切替、Preferences、矩形選択（D-SCOPE-11）
- 視点切替キューブ、頂点・面へのスナップ、コンポーネントのコピー / ペースト、Show Additional Properties、表示・選択ロックの切替、インポート設定の編集、Project Settings、スタックトレースからソースを開く、ボーンの表示とクリック選択（D-SCOPE-13）
- アニメーションのブレンドとステートマシン、IK、揺れもの（spring bone）、表情（モーフ）
- 雲、天候の変化
- モバイル、Vulkan、Metal、物理、オーディオ、ビルドとパッケージング
- 複数のパスを 1 つのネイティブレンダーパスにまとめる機能（モバイル向け）

将来の課題（今の計画には入れない）は 04_open_issues.md の §10。

## 21. ECS（エンティティ・コンポーネント・システム）

エンジンは ECS ベースで作る（D-ECS-01〜05）。細目の未決事項は 04_open_issues.md の Q-ECS。

| ID | 要件 | 時期 | 受け入れ条件 |
|---|---|---|---|
| FR-ECS-01 | シーンの中身をエンティティとコンポーネント（データだけの構造体）で持つ。EnTT を `Scene` / `Entity` のラッパ越しに使う | P1（M2） | エンティティの作成と削除、コンポーネントの追加と削除の CPU テスト |
| FR-ECS-02 | 親子関係をコンポーネントで持ち、Transform のシステムが親から順にワールド行列を計算する | P1（M2） | 親子を組んだときのワールド行列の CPU テスト |
| FR-ECS-03 | 処理はシステムに書く。システムは C++ のマクロで自己登録し、決まった順番で毎フレーム実行する | P1（M2） | 新しいシステムを足すときに既存ファイルの変更が 0。実行順の CPU テスト |
| FR-ECS-04 | 描画はシステムが ECS から描画用のデータ（メッシュ、マテリアル、ライト、カメラ、Volume）を取り出して RenderGraph に渡す。RenderGraph のパスは ECS を直接見ない | P1（M2） | ECS に載せ替えたあとも Sponza の画像テストが一致する |
| FR-ECS-05 | コンポーネントの型情報（Reflection）を C++ のマクロで登録する。Inspector・保存・エディタとの同期は、この型情報を使う（FR-EDT-02） | P1（M2） | 型情報の列挙と、JSON への往復の CPU テスト |
| FR-ECS-06 | エディタ（C#）も、同じ型情報にもとづくエンティティとコンポーネントの形でデータを持つ（編集用の正のデータ。D-ECS-04） | P1（M2） | C# のデータを JSON に保存し、ランタイムが読んで同じワールドになる |
| FR-ECS-07 | M3 以降に足す機能（ライト、影、スキニングとボーン、Volume、GI の設定）も、コンポーネントとシステムとして足す | 各マイルストーン | 各機能の受け入れ条件に従う |

## 22. デモ、時間、1 日の経過、アニメーション

到達点は 1 日の経過デモ（D-SCOPE-09）。細目の未決事項は 04_open_issues.md の Q-ANIM、Q-TOD、Q-PLAY、Q-DEMO。

| ID | 要件 | 時期 | 受け入れ条件 | 画面 |
|---|---|---|---|---|
| FR-TIME-02 | 再生と停止: 再生中は、ランタイムの ECS のシステムが毎フレーム動く。再生中の変化はランタイムの中だけで起こし、停止したらエディタのデータを送り直して元に戻す（D-EDT-14） | P1（M2） | 再生 → 停止のあと、ランタイムのワールドが再生前と一致する（CPU テスト） | S-01 |
| FR-TIME-03 | システムに経過時間を渡す。時間の進む速さ（Time Scale）を変えられる | P1（M2） | 固定の経過時間で N フレーム進めた結果が毎回同じになる（CPU テスト） | — |
| FR-TOD-01 | Time Of Day コンポーネント: 時刻（0.0〜1.0 の float。D-TOD-01）、1 日の長さ（秒）、Sun Source。インスペクタでは時刻を 0〜1 のスライダーで動かす。停止中も動かせる | M3 | ViewModel テスト。保存 → 読み込みの往復 | S-16 |
| FR-TOD-02 | 時刻から太陽（Directional Light）の向きを決めるシステム。0.0 = 真夜中、0.25 = 日の出、0.5 = 南中、0.75 = 日の入り（D-TOD-02）。再生中は時刻が進み、1.0 を超えたら 0.0 に戻る | M3 | 時刻 0 / 0.25 / 0.5 / 0.75 での太陽の向きと、1.0 をまたぐときの CPU テスト | — |
| FR-TOD-03 | 大気散乱の空、影、環境光が太陽の向きに追従する（FR-RND-04、FR-RND-05）。環境キューブの作り直しは数フレームに分ける（Q-TOD-03） | M3 | 時刻 4 パターンの画像テスト（`test_time_of_day`。時刻は固定） | — |
| FR-TOD-04 | 遠くの景色がかすむ表現（空気遠近） | M3 | 画像テスト | — |
| FR-TOD-05 | 自動露出（FR-PP-03）が、昼と夜の明るさの差に追従する | M4-05 | 昼と夜の時刻で、読み戻した EV が期待値に収束する | — |
| FR-ANIM-01 | アニメーションのクリップを読み込む（VRM Animation の `.vrma`。Q-ANIM-01）。Project にアセットとして並ぶ | M3.5 | CPU テスト: ボーンごとのキーフレームが読める | S-06 |
| FR-ANIM-02 | Animator コンポーネント（Clip、Speed、Loop）と、再生中にボーンの Transform を毎フレーム更新するシステム（D-ANIM-01）。範囲はクリップ 1 本のループ再生（D-ANIM-02） | M3.5 | 時間 t でのボーンの姿勢が CPU 参照値と一致する。時間を固定した画像テスト（`test_animation_pose`） | S-16 |
| FR-ANIM-03 | アニメーション中は、スキニング（FR-TOON-05）を毎フレーム実行する。前フレームの頂点位置を持ち、モーションベクトルに使う（M5） | M3.5、M5 | 画像テスト | — |
| FR-DEMO-01 | デモ v1: 屋外のシーンで、キャラクターがアニメーションし、時刻が 0 から 1 まで進む。空、影、露出が追従する。エディタから再生、一時停止、時刻と速さの変更ができる | Phase 2 の終わり | 目視（L3）。時刻 4 パターンの画像テスト | S-01、S-16 |
| FR-DEMO-02 | デモ v2: Surface Cache GI の間接光も時刻に追従する | Phase 3 の終わり | 目視（L3）。時間安定性は FR-GI-04 に従う | — |
