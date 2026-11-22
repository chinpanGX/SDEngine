# FR-RHI-05 シェーダのホットリロードと PSO キャッシュ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3.1 とその下の注記（シェーダの監視の分担））、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の「ホットリロード」の行、決定記録、規約から作った。FR-RHI-02 の `ShaderCompiler`、`RootSignature`、`GraphicsPipelineState` と、FR-TASK-01〜03 の上に作る。

### 受け入れ条件（仕様書のまま）

1. シェーダファイルの最終更新時刻から、新しい PSO で描いた最初のフレームの提出までを 10 回測り、最大値が 1.0 秒以下（1 秒は 01 の値）。
2. 壊れたシェーダを保存すると、ログにエラー行が出て（エディタの Console ができたあとは、Console にも出る。FR-EDT-12）、描画は前の PSO のまま続く。

あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RHI | `RHI/ShaderCompiler.h/.cpp`（足す） | `ShaderIncludeHandler`（`.cpp` の中）、`ShaderBinary::dependencies` | `IDxcIncludeHandler` を実装し、`#include` で読んだファイルを記録する。インクルードしたファイルが変わったときも、そのシェーダを作り直すため |
| Core | `Core/FileWatcher.h/.cpp` | `SDEngine::FileWatcher` | フォルダ（サブフォルダを含む）の変更を `ReadDirectoryChangesW` で受け取る。受け取るスレッドは `SDEngine::StartThread()` で作る（D-ENG-38）。`TakeChangedPaths()` で、メインスレッドから変わったファイルの一覧を受け取る（メンバの `std::vector` を使い回す。D-ENG-37）。置き場所は [project-structure](../../project-structure.md) の Core（Platform のファイル監視） |
| RHI | `RHI/PipelineCache.h/.cpp` | `SDEngine::RHI::PipelineCache` | PSO の設定（シェーダのパス、入口、段、描画先の形式など）を鍵にして PSO を持つ。同じ設定の PSO を 2 回作らない。呼び出し側は `PipelineHandle` を持ち、毎フレーム `Get(handle)` で今の PSO を受け取る（差し替えが次のフレームから見える） |
| RHI | `RHI/PipelineCache.h/.cpp` | `PipelineCache::Reload(std::span<const std::string> changed_paths)` | 変わったファイルを使う PSO を探し、コンパイルし直す。成功したら PSO を差し替え、失敗したらコンパイラの文（何行目のどんなエラーか。`ShaderError`）を `SDEngine::LogError` に書き、前の PSO を残す |
| Runtime.exe | `main.cpp`（変える） | — | シェーダのフォルダを `FileWatcher` で見張り、毎フレーム `TakeChangedPaths()` を `PipelineCache::Reload()` に渡す |

- シェーダの監視と再コンパイルは、ランタイム（シェーダシステム）が自前で持ち、そのまま残す。エディタ（FR-PRJ-03）はシェーダの変更を送らない（[10_RHI](../../仕様書/描画/10_RHI.md) §3.1 の下の注記）。
- 見張るフォルダは、FR-RHI-02 の「確認したいこと」の 3（シェーダのファイルの置き場所）に従う。
- コンパイルするスレッドは「確認したいこと」の 2。
- 毎フレーム通る処理（`TakeChangedPaths()`、`Get(handle)`）は、定常状態でヒープを確保しない（D-ENG-37）。変更があったときの再コンパイルは「編集のとき」にあたるので、確保してよい。

### 手順

1. `ShaderCompiler` に `#include` を足す。インクルードしたファイルの記録をテストで確かめる（下の 1）。
2. `FileWatcher` を作る。一時フォルダのファイルを書き換えて、変更が届くテストを先に書く（下の 2）。
3. `PipelineCache` を作る。同じ設定で 2 回作らないこと、差し替え、失敗したら前のまま、をテストで確かめる（下の 3）。
4. 時間を測るテスト（下の 4）を通す。
5. Runtime.exe につなぎ、窓を開いたままシェーダを書き換えて色が変わることを、スクリーンショットで残す。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RHI/`、`Tests/Runtime.Tests/Core/`）

```cpp
// RHI/ShaderCompilerTests.cpp（足す）
TEST_CASE("ShaderCompiler resolves #include and records the included files")
{
    // 一時フォルダに Common.hlsli と Main.hlsl（#include "Common.hlsli"）を書き、
    // コンパイル結果の dependencies に Common.hlsli が入る
}

// Core/FileWatcherTests.cpp
TEST_CASE("FileWatcher reports a file written in the watched folder")
{
    // 一時フォルダを見張り、ファイルを書き換えたあと、TakeChangedPaths() を 2 秒まで繰り返して、そのパスが届く
}

// RHI/PipelineCacheTests.cpp（受け入れ条件 2 を含む）
TEST_CASE("a broken shader keeps the previous PSO and logs the compiler error")
{
    // 赤を出すシェーダで PSO を作って描き、壊したシェーダに書き換えて Reload する。
    // Get(handle) が同じ PSO を返し、描いた画素は赤のまま。ログのエラー行は、子プロセスのテスト（ChildProcess.h）で
    // 標準エラーにファイル名と行番号が出ることを確かめる。
}

// RHI/ShaderHotReloadTests.cpp（受け入れ条件 1）
TEST_CASE("hot reload reaches the first submitted frame within 1.0 s, 10 times")
{
    std::vector<double> seconds;
    for (uint32_t i = 0; i < 10; ++i)
    {
        // 1. 出す色を変えたシェーダを書き、そのファイルの最終更新時刻を読む
        // 2. フレームを回し、TakeChangedPaths() → Reload() → 描画 → 提出 を繰り返す
        // 3. 新しい PSO で描いたフレームを提出した時刻と、最終更新時刻の差を記録する（色の読み戻しで新しい PSO を確かめる）
    }
    MESSAGE("hot reload max seconds: " << std::ranges::max(seconds));
    CHECK(std::ranges::max(seconds) <= 1.0);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 10 回の最大値が 1.0 秒以下 | `ShaderHotReloadTests` | doctest の結果と、`Build/test-log.txt` の「hot reload max seconds」の行 |
| 2. 壊れたシェーダでエラー行が出て、前の PSO のまま | `PipelineCacheTests` の「broken shader」 | doctest の結果、子プロセスの標準エラーのエラー行 |
| `#include` とファイルの監視 | `ShaderCompilerTests`、`FileWatcherTests` | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| Runtime.exe で実際に差し替わる | 手順 5 | スクリーンショット（L3 の代わりにはしない） |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- Console に出すこと（FR-EDT-12）は、エディタの Console を作るときに確かめる。

### 実装で確かめること

- 最終更新時刻（`std::filesystem::file_time_type`）と提出の時刻を、同じ時計に揃えて引けるか（`std::chrono::clock_cast` で `system_clock` に揃える案）。
- エディタの保存は、1 回の保存で変更の通知が複数回来たり、書き込み中でファイルが開けなかったりする。開けなかったら次のフレームで読み直す形で、1.0 秒に収まるか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **「PSO キャッシュ」の中身。** メモリ上の表だけか、ディスクへの保存（`ID3D12PipelineLibrary`）も含むか（おすすめ: メモリ上の表だけ。同じ設定の PSO を 2 回作らず、ホットリロードで差し替える。ディスクへの保存は、起動の時間が問題になったら測って考える）。
2. **コンパイルをワーカー（FR-TASK-02）で行ってよいか。** D-ENG-09 は「ワーカーでは RHI に触らない」とする。DXC のコンパイルは D3D12 のデバイスに触らないが、`ShaderCompiler` は RHI のライブラリにある（おすすめ: DXC のコンパイルはワーカーで行い、PSO を作って差し替えるのは `SwitchToMainThread()` のあと。これに合わせて、Runtime.exe のメインループで段階を回す（FR-TASK-03 の「確認したいこと」の 5））。
3. **シェーダのファイルの置き場所**は、FR-RHI-02 の「確認したいこと」の 3 で決まるのを待つ。
