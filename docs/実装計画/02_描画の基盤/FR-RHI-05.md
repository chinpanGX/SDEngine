# FR-RHI-05 シェーダのホットリロードと PSO キャッシュ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3.1 とその下の注記（シェーダの監視の分担））、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の「ホットリロード」の行、決定記録（D-ENG-09、D-ENG-37、D-ENG-38、D-ENG-52、D-ENG-53、D-ENG-55）、規約から作った。FR-RHI-02 の `ShaderCompiler`、`RootSignature`、`GraphicsPipelineState` と、FR-TASK-01〜04 の上に作る。最初に非同期処理を使う要件なので、ここで Runtime.exe のメインループに `TaskScheduler` をつなぐ（D-ENG-55）。

### 受け入れ条件（仕様書のまま）

1. シェーダファイルの最終更新時刻から、新しい PSO で描いた最初のフレームの提出までを 10 回測り、最大値が 1.0 秒以下（1 秒は 01 の値）。
2. 壊れたシェーダを保存すると、ログにエラー行が出て（エディタの Console ができたあとは、Console にも出る。FR-EDT-12）、描画は前の PSO のまま続く。

あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/ShaderCompiler.h/.cpp`（足す） | `ShaderIncludeHandler`（`.cpp` の中）、`ShaderBinary::dependencies` | `IDxcIncludeHandler` を実装し、`#include` で読んだファイルを記録する。インクルードしたファイルが変わったときも、そのシェーダを作り直すため。D3D12 のデバイスに触らないので、ワーカーから呼んでよい（D-ENG-53） |
| Core | `Core/FileWatcher.h/.cpp` | `SDEngine::FileWatcher` | フォルダ（サブフォルダを含む）の変更を `ReadDirectoryChangesW` で受け取る。受け取るスレッドは `SDEngine::StartThread()` で作る（D-ENG-38）。`TakeChangedPaths()` で、メインスレッドから変わったファイルの一覧を受け取る（メンバの `std::vector` を使い回す。D-ENG-37）。置き場所は [project-structure](../../project-structure.md) の Core（Platform のファイル監視） |
| RenderHardwareInterface | `RenderHardwareInterface/PipelineCache.h/.cpp` | `SDEngine::RenderHardwareInterface::PipelineCache` | メモリ上の表だけを持つ（ディスクへの保存（`ID3D12PipelineLibrary`）は作らない）。PSO の設定（シェーダのパス、入口、段、描画先の形式など）を鍵にして PSO を持ち、同じ設定の PSO を 2 回作らない。呼び出し側は `PipelineHandle` を持ち、毎フレーム `Get(handle)` で今の PSO を受け取る（差し替えが次のフレームから見える） |
| RenderHardwareInterface | `RenderHardwareInterface/PipelineCache.h/.cpp` | `FindAffected(std::span<const std::string> changed_paths)`、`Replace(handle, ShaderBinary...)` | 変わったファイル（`dependencies` を含む）を使う PSO の一覧を返す。`Replace` はメインスレッドだけで呼び、PSO を作って差し替える（D-ENG-53） |
| RenderPipeline | `RenderPipeline/ShaderHotReload.h/.cpp` | `SDEngine::RenderPipeline::ShaderHotReload` | `FileWatcher` と `PipelineCache` をつなぐ。毎フレーム、メインスレッドで `TakeChangedPaths()` を受け、影響する PSO ごとにタスクを走らせる: `co_await Async::SwitchToThreadPool()` → DXC でコンパイル → `co_await Async::SwitchToMainThread()` → 成功なら `Replace`、失敗ならコンパイラの文（何行目のどんなエラーか。`ShaderError`）を `SDEngine::LogError` に書いて前の PSO を残す。同じ PSO のコンパイルが走っている間に変更が来たら、終わったあとにもう 1 回だけ回す |
| Runtime.exe | `main.cpp`（変える） | — | `main` の最初で `SDEngine::TaskScheduler` を作る。毎フレーム `BeginFrame()` のあと `RunTiming(Initialization)`、`RunTiming(Simulation)`、`RunTiming(Presentation)` を順に回す（システムはまだ無いので、段階の続きの再開だけ。D-ENG-55）。元のフォルダ `Runtime/Shaders/`（場所はビルドのときに渡すか `--shader-dir` で受ける）を `ShaderHotReload` で見張り、元のフォルダが無いときだけ exe の隣の `Shaders/` を読む（D-ENG-57） |

- シェーダの監視と再コンパイルは、ランタイム（シェーダシステム）が自前で持ち、そのまま残す。エディタ（FR-PRJ-03）はシェーダの変更を送らない（[10_RHI](../../仕様書/描画/10_RHI.md) §3.1 の下の注記）。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする。ホットリロードは、元のフォルダ `Runtime/Shaders/` を見張る（D-ENG-57。書き換えたシェーダがビルドし直さなくても反映されるように。元のフォルダが無いときだけ、コピー先を読む）（D-ENG-52）。見張るフォルダは引数で受け、テストでは一時フォルダを渡す。
- DXC のコンパイルはワーカー、PSO の作成と差し替えはメインスレッド（D-ENG-09、D-ENG-53）。
- 毎フレーム通る処理（`TakeChangedPaths()`、`Get(handle)`、段階を回すこと）は、定常状態でヒープを確保しない（D-ENG-37）。変更があったときの再コンパイルは「編集のとき」にあたるので、確保してよい。

### 手順

1. `ShaderCompiler` に `#include` を足す。インクルードしたファイルの記録をテストで確かめる（下の 1）。
2. `FileWatcher` を作る。一時フォルダのファイルを書き換えて、変更が届くテストを先に書く（下の 2）。
3. `PipelineCache` を作る。同じ設定で 2 回作らないこと、差し替え、をテストで確かめる（下の 3）。
4. `ShaderHotReload` を作る。ワーカーでコンパイルし、メインスレッドで差し替えること、失敗したら前のまま、をテストで確かめる（下の 3）。
5. 時間を測るテスト（下の 4）を通す。
6. Runtime.exe の `main` で `TaskScheduler` を作って段階を回し、`ShaderHotReload` をつなぐ。窓を開いたまま `Runtime/Shaders/` のシェーダを書き換えて（ビルドし直さずに）色が変わることを、スクリーンショットで残す（D-ENG-57）。
7. `RunTests.bat` を Debug と Release で実行する（Runtime.exe の起動と、L2 の画像テストが通ったままであること）。

### テストコード（`Tests/Runtime.Tests/RenderHardwareInterface/`、`Tests/Runtime.Tests/Core/`、`Tests/Runtime.Tests/RenderPipeline/`）

```cpp
// RenderHardwareInterface/ShaderCompilerTests.cpp（足す）
TEST_CASE("ShaderCompiler resolves #include and records the included files")
{
    // 一時フォルダに Common.hlsli と Main.hlsl（#include "Common.hlsli"）を書き、
    // コンパイル結果の dependencies に Common.hlsli が入る
}

TEST_CASE("ShaderCompiler can compile on a worker thread")  // D-ENG-53
{
    SDEngine::TaskScheduler scheduler;
    const auto binary = SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([] {
        return CompileForTest(TRIANGLE_SHADER_PATH);  // ワーカーで DXC を呼ぶ
    }));
    CHECK(binary.has_value());
}

// Core/FileWatcherTests.cpp
TEST_CASE("FileWatcher reports a file written in the watched folder")
{
    // 一時フォルダを見張り、ファイルを書き換えたあと、TakeChangedPaths() を 2 秒まで繰り返して、そのパスが届く
}

// RenderHardwareInterface/PipelineCacheTests.cpp
TEST_CASE("the same pipeline settings create the PSO only once")
{
    // 同じ設定で 2 回 Create し、同じ handle と同じ PSO が返る
}

// RenderPipeline/ShaderHotReloadTests.cpp（受け入れ条件 2 を含む）
TEST_CASE("a broken shader keeps the previous PSO and logs the compiler error")
{
    // 赤を出すシェーダで PSO を作って描き、壊したシェーダに書き換える。RunFrame を回してコンパイルの終わりを待つ。
    // Get(handle) が同じ PSO を返し、描いた画素は赤のまま。ログのエラー行は、子プロセスのテスト（ChildProcess.h）で
    // 標準エラーにファイル名と行番号が出ることを確かめる。
}

TEST_CASE("the PSO is replaced on the main thread after compiling on a worker")  // D-ENG-53
{
    // Replace の中で IsMainThread() が真であることと、コンパイルの関数が IsWorkerThread() で呼ばれたことを記録して確かめる
}

TEST_CASE("hot reload reaches the first submitted frame within 1.0 s, 10 times")  // 受け入れ条件 1
{
    SDEngine::TaskScheduler scheduler;
    std::vector<double> seconds;
    for (uint32_t i = 0; i < 10; ++i)
    {
        // 1. 出す色を変えたシェーダを書き、そのファイルの最終更新時刻を読む
        // 2. フレームを回し（BeginFrame と 3 つの RunTiming）、変更の受け取り → ワーカーでコンパイル → 差し替え → 描画 → 提出 を繰り返す
        // 3. 新しい PSO で描いたフレームを提出した時刻と、最終更新時刻の差を記録する（色の読み戻しで新しい PSO を確かめる）
    }
    MESSAGE("hot reload max seconds: " << std::ranges::max(seconds));
    CHECK(std::ranges::max(seconds) <= 1.0);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 10 回の最大値が 1.0 秒以下 | `ShaderHotReloadTests` の「within 1.0 s」 | doctest の結果と、`Build/test-log.txt` の「hot reload max seconds」の行 |
| 2. 壊れたシェーダでエラー行が出て、前の PSO のまま | `ShaderHotReloadTests` の「broken shader」 | doctest の結果、子プロセスの標準エラーのエラー行 |
| `#include`、ファイルの監視、PSO を 2 回作らない | `ShaderCompilerTests`、`FileWatcherTests`、`PipelineCacheTests` | doctest の結果 |
| コンパイルはワーカー、差し替えはメインスレッド（D-ENG-53） | `ShaderCompilerTests` の「worker thread」、`ShaderHotReloadTests` の「main thread」 | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| Runtime.exe で実際に差し替わる | 手順 6 | スクリーンショット（L3 の代わりにはしない） |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- Console に出すこと（FR-EDT-12）は、エディタの Console を作るときに確かめる。

### 実装で確かめること

- 最終更新時刻（`std::filesystem::file_time_type`）と提出の時刻を、同じ時計に揃えて引けるか（`std::chrono::clock_cast` で `system_clock` に揃える案）。
- エディタの保存は、1 回の保存で変更の通知が複数回来たり、書き込み中でファイルが開けなかったりする。開けなかったら次のフレームで読み直す形で、1.0 秒に収まるか。
- DXC の `IDxcCompiler3` を複数のワーカーから同時に使えるか。使えなければ、ワーカーごとにインスタンスを作るか、コンパイルを 1 本ずつにする。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 「PSO キャッシュ」はメモリ上の表だけ。ディスクへの保存は、起動の時間が問題になったら測って考える。
- DXC のコンパイルはワーカーで行い、PSO の作成と差し替えは `SwitchToMainThread()` のあとメインスレッドで行う（D-ENG-53）。これに合わせて、Runtime.exe のメインループで 3 つの段階を回す（D-ENG-55）。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーし、ホットリロードは元のフォルダ `Runtime/Shaders/` を見張る（D-ENG-57）。
