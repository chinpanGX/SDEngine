# NFR-12 Runtime の起動処理の分割

| 項目 | 内容 |
|---|---|
| まとまり | [05 Runtime の起動処理の分割](../05_Runtimeの起動処理の分割.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、決定記録（D-PH-44、D-PH-45、D-ENV-09、D-ENG-37、D-ENG-51、D-PH-42）、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md)、[project-structure](../../project-structure.md) から作った。行の番号は 2026-11-23 の `main`（4d76396）の `Runtime/Runtime/main.cpp`。作業中だったブランチのマージで変わるので、着手するときに `rg -n` で見出しのコメントを探し直す。

要件: Runtime.exe の起動処理（`Runtime/Runtime/main.cpp`）を役割ごとのファイルに分け、機能を足すときに `main.cpp` を書き換えずに済むようにする。動きは変えない。

### 受け入れ条件（仕様書のまま）

1. `Runtime/Runtime/main.cpp` は 150 行以下で、起動の引数の解析と、実行の種類（通常、ヘッドレス、`--emit-protocol`）の振り分けだけを持つ。
2. 分けた先の `Runtime/Runtime/App/` の各 `.cpp` は 400 行以下。
3. (1) と (2) は L1 の検査（`Tests/Check-SourceSize.ps1`）で確かめる。
4. 分ける前と動きが同じ: `RunTests.bat` の Debug と Release を絞り込み無し（UI 自動化も全部）で回し、結果の行（PASS、FAIL、SKIP と件数。時間は除く）が分ける前と同じ。golden、期待値、許容値は書き換えない。

### 作るファイルとクラス

置き場所は `Runtime/Runtime/App/`（exe のプロジェクトの中。ほかのライブラリからは使わないので、ライブラリは作らない）。名前空間は `SDEngine::App`。どれも `Runtime.vcxproj` に `ClCompile` と `ClInclude` の行を足す。

| ファイル | 中身 | 元の場所（4d76396 の行） |
|---|---|---|
| `Runtime/Runtime/main.cpp` | `main()` だけ。COM の初期化、`ParseCommandLine`、実行の種類の振り分け（`EmitProtocol`、`RunHeadless`、`RunApp`）、終了コードを返す | 1691〜1736 |
| `App/ProtocolEmitter.h/.cpp` | `EmitProtocol`、`WriteBinaryFile` | 213〜303 |
| `App/HeadlessRun.h/.cpp` | `RunHeadless`、`MakeCameraFor`（`--scene` の画像テストの実行） | 422〜654 |
| `App/RuntimeApp.h/.cpp` | `RunApp(const CommandLineOptions&)`。下の部品を、今と同じ順に作り、ループを回し、片付けて、終了コードを返す。部品の作る順と壊す順は、ここだけが決める（200 行以下を目安） | 825〜835、1657〜1690 |
| `App/EditorConnection.h/.cpp` | `EditorConnection`。接続と再試行、Hello、`ReportProgress`、初期化の完了の知らせ、Stats の送信（10 Hz）、HelloReject のときの終了コード | 664〜780 の一部、869〜903、1116〜1139 |
| `App/GraphicsContext.h/.cpp` | `GraphicsContext`。窓、Device、SwapChain、FrameResources、GpuTimer、シェーダのコンパイル、DescriptorHeap、RootSignature、PipelineCache、ShaderHotReload、Assets/ のテクスチャの監視、埋め込みの子ウィンドウの描き先の切り替え（`active_swap_chain`） | 904〜941、1003〜1115 |
| `App/SceneViewTools.h/.cpp` | `SceneViewTools`。Scene View のカメラ、クリック選択（`PollPicking`、`CancelPendingPicks`）、QueryNodeTree、ギズモ、ビューの子ウィンドウ（view_host、view_surface） | 304〜421、655〜663、942〜1002 |
| `App/DebugTools.h/.cpp` | `DebugTools`。Rendering Debugger と、Memory、Volume、Render Graph のパネルの値の元、Display Stats、CaptureFrame、`--measure-latency`、Render Graph Viewer への送信、`LogMemoryUsage` | 185〜194、1140〜1236 |
| `App/SceneSource.h/.cpp` | `SceneSource`。GUID の表（`FindProjectDirectory`）、`SceneHolder`、`--gltf` の表示、ECS のシーンの描画の準備、Volume の Profile の引き方、システムの順番（`BuildSchedule`、`LogExecutionOrder`） | 781〜824、836〜868、1237〜1308 |
| `App/FrameLoop.h/.cpp` | `RunFrameLoop(...)`。1 フレームを 4 つの関数に分ける: `ReceiveEditorCommands`（1317〜1378）、`UpdateScene`（システムの実行、Scene View のカメラ。1379〜1398）、`RecordFrame`（描画のコマンドの記録。1399〜1591）、`FinishFrame`（Present、計測、Stats、Pass timings。1592〜1656）。`RecordFrame` が 400 行に収まらなければ、描画の種類（`--gltf`、ECS のシーン、テストの三角形）ごとの関数に分ける | 1309〜1656 |
| `Tests/Check-SourceSize.ps1` | 受け入れ条件 1〜2 の検査。`main.cpp` が 150 行以下、`Runtime/Runtime/App/*.cpp` が各 400 行以下でなければ FAIL にし、行数を出す（ASCII だけで書く） | 新規 |
| `Tests/RunTests.bat` | L1 に `Check-SourceSize.ps1` の行を足す（「L1 license ledger」と同じ形。ビルドに依存しない） | 変更 |

- 部品（`EditorConnection`、`GraphicsContext`、`SceneViewTools`、`DebugTools`、`SceneSource`）は、今の `Run()` のローカル変数をメンバにした構造体にする。**メンバの宣言の順は、今のローカル変数の宣言の順のまま**にする（今のコメントにある「device と swap_chain より後ろに置く」「view_host は surface より先に壊す」などの壊す順を保つため。C++ のメンバは宣言の逆順に壊れる）。部品をまたぐ順（例: `GraphicsContext` の device より後に壊れてはいけないもの）は、`RuntimeApp` の中の部品の宣言の順で保つ。
- 部品は `static Result<T> Create(...)` で作る（今の `Device::Create` などと同じ形。[coding-style](../../rules/coding-style.md) のエラー処理）。失敗したときのログと終了コードは、今と同じ文と値にする（`ExitCodes.h`）。
- 部品どうしは参照で渡す。新しい自己登録の仕組みや、イベントの仕組みは作らない（この要件は分けるだけ。D-PH-44）。
- `TestScenes.cpp`（914 行）は、この要件では分けない（受け入れ条件は `main.cpp` と `App/` だけ）。

### 手順

1. **分ける前の結果を残す（受け入れ条件 4 の基準）:** 着手した時点の worktree で、`Tools/Run-Tests.ps1 -WorkTree <worktree>` と `-Configuration Release` を絞り込み無しで回し、`Build/test-results.txt` を `Build/baseline-Debug.txt`、`Build/baseline-Release.txt` に写す。どちらかが PASS でなければ、分ける前に止めて報告する（分けたせいかどうかが分からなくなるため）。
2. **検査を先に作る:** `Tests/Check-SourceSize.ps1` と `RunTests.bat` の行を足し、今の `main.cpp`（1,700 行台）で FAIL になることを確かめる（[development-rules](../../development-rules.md) §4 の「失敗を確認」）。
3. **小さいものから移す:** `ProtocolEmitter` → `HeadlessRun` の順に移す。どちらも `Run()` の外の関数なので、移すだけで済む。移すたびに `Tools/sd.ps1 build -Project Runtime` と、`Runtime.Tests.exe -tc="*emit-protocol*"`、画像テスト（`Run-Tests.ps1 -Filter none` の L2 image の行）で確かめる。
4. **部品を 1 つずつ移す:** `EditorConnection` → `GraphicsContext` → `SceneViewTools` → `DebugTools` → `SceneSource` の順（`Run()` の中で作られる順）。1 つ移すごとにビルドし、`Run-Tests.ps1 -Filter "FullyQualifiedName~Connection"` のように、その部品を使う UI テストのクラスで確かめる（EditorConnection は `Connection`、SceneViewTools は `SceneView`、DebugTools は `Debugger` と `Latency`、SceneSource は `Sync`）。
5. **ループを移す:** `FrameLoop` に移し、4 つの関数に分ける。
6. **`RuntimeApp` と `main.cpp` を仕上げる:** `Run()` を `RunApp` にし、`main.cpp` を `main()` だけにする。
7. `Tools/Format-Changed.ps1` で整形し、`Tools/Gen-CompileCommands.ps1` で clangd 用のファイルを作り直す（`.vcxproj` を変えたため）。

### テストコード

この要件は動きを変えないので、新しい単体テストは書かない。動きは、今ある L1、L2 のテストで確かめる（Runtime.exe を起動するもの: `EmitProtocolTests`、`VolumeInputBuilderTests` の Runtime.exe の部分、`RunTests.bat` の「L1 Runtime.exe draws 3 frames」、L2 の画像テストと決定性、`Editor.UiTests` の Connection、Sync、SceneView、Placement、Hierarchy、Debugger、Latency、Playback、Shortcuts、Project の統合テスト、`Editor.Tests` の `RuntimeStartupTests`、`RuntimeConnectionManagerTests`）。

`Tests/Check-SourceSize.ps1` の形:

```powershell
# Check the size of the Runtime startup code (NFR-12). ASCII only.
param([string]$Root = (Split-Path -Parent $PSScriptRoot))
$fail = $false
$main = Join-Path $Root 'Runtime\Runtime\main.cpp'
$n = (Get-Content -LiteralPath $main).Count
"main.cpp: $n lines (limit 150)"
if ($n -gt 150) { $fail = $true }
foreach ($f in Get-ChildItem -LiteralPath (Join-Path $Root 'Runtime\Runtime\App') -Filter *.cpp -ErrorAction SilentlyContinue) {
    $n = (Get-Content -LiteralPath $f.FullName).Count
    "App\$($f.Name): $n lines (limit 400)"
    if ($n -gt 400) { $fail = $true }
}
if ($fail) { exit 1 }
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `main.cpp` が 150 行以下で、振り分けだけ | `RunTests.bat` の L1 の `Check-SourceSize.ps1` の行が PASS。検証の担当が `main.cpp` を読み、`main()` のほかに関数が無いことを確かめる | `test-results.txt` の行、`test-log.txt` の行数の出力 |
| 2. `App/` の各 `.cpp` が 400 行以下 | 同じ検査の行が PASS | 同上 |
| 3. L1 の検査で確かめる | `RunTests.bat` に検査の行があり、手順 2 で FAIL を確かめたこと | `test-results.txt`、手順 2 の FAIL の出力 |
| 4. 分ける前と動きが同じ | `Run-Tests.ps1` を Debug と Release で絞り込み無しで回し、手順 1 の基準と比べる。比べ方: 両方の `test-results.txt` から、1 行目（日時）と ` - build time ... s` を除いて `Compare-Object` する。違うのは、足した `Check-SourceSize.ps1` の行だけであること。`git diff --stat <着手の前のコミット> -- Tests/` に、足した `Tests/Check-SourceSize.ps1` と `Tests/RunTests.bat` のほかの変更が無いこと（golden、期待値、許容値を書き換えていない） | 比べた結果、`git diff --stat` の出力 |

### 実装で確かめること

- **壊す順:** 今のコメントにある順（`view_host` は `view_surface` より先、`hot_reload` と `pipeline_cache` は `root` と `device` より先、テクスチャの表は `frames`、`heap`、`device` より先、`camera_service` は `view_surface` と `view_host` より後）を、部品の中のメンバの順と、`RuntimeApp` の部品の順で保てているか。Debug Layer のエラーと警告が 0（NFR-02。`Runtime.exe draws 3 frames` の行と、画像テストの `--debug-layer`）で確かめる。
- **毎フレームのヒープ確保:** 分けたことで、毎フレームの処理に `std::function` や一時的な `std::string` を足していないか（D-ENG-37）。ラムダを部品の外へ渡すときは、関数の参照かテンプレートで渡す。
- **終了コード:** HelloReject、初期化の失敗、`--frames` の終わり、窓を閉じたときの終了コードが今と同じか（`ExitCodes.h`、`EditorLifetimeTests`、`RuntimeStopIntegrationTests`）。
- **`--measure-latency`（NFR-10）:** 測る位置（命令を受けたフレームと、反映した画像を Present したフレーム）が、関数を分けたあとも同じ所にあるか（`SceneViewLatencyTests`）。

### 作る順番の注意

- 保留を外すのは、2026-11-23 20:45 の時点で作業中だったブランチ（`impl/03r`、`impl/06`、`impl/06b`、`impl/06c`、`impl/07`、`impl/08`、`impl/09`、`impl/15`）がすべて `main` に入ったあと（D-PH-45。[まとまりのファイル](../05_Runtimeの起動処理の分割.md)）。それらが終わりに近づいたら、新しいブランチを始めない。
- 作るあいだは、ほかの worktree に新しい要件を割り当てない（`main.cpp` を触る要件と衝突するため）。作り終えて `main` にマージしたら、ほかの worktree は `Tools/Use-Worktree.ps1` で `main` を取り込んでから、次の要件に入る。
- 分けたあとの要件は、`main.cpp` ではなく、役割の合う `App/` のファイルに足す。

### 先に要るもの

- 03 のまとまりのすべて（`main.cpp` の今の中身を作った要件。`main` にマージ済み）。
- 「RunTests.bat による一括検証」（NFR-06）の L1 の行の形（「L1 license ledger」。03 で作った）。
- `Tools/Run-Tests.ps1`（D-PH-42）。

### 確認したいこと

なし（分け方は D-PH-44 と、この作業の計画で決めた。実装中に決まっていない細部に当たったら、実装者が自己解決する。D-PH-41）。
