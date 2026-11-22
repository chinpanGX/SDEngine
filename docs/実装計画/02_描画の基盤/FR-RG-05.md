# FR-RG-05 パスごとの PIX マーカーとタイムスタンプ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.5（PIX は任意）、決定記録（D-ENG-37、D-ENG-42）、規約から作った。FR-RG-01〜03 の上に作る。PIX は任意で、PIX があるかどうかを合否の条件にしない（U-03-3）。

### 受け入れ条件（仕様書のまま）

パスごとの GPU 時間が取れる。PIX を合否の条件にしない（U-03-3）。「PIX でパス名が見える」に替えて:

1. マーカーのラッパが Begin / End の呼び出しを CPU に記録し、Begin と End の数が等しく、パス名の集合が、カリングされないパスの名前の集合と完全一致する。
2. 1 フレームのタイムスタンプを読み戻し、各パスの時間が 0 より大きく有限で、パスの数が 1 と等しい。

PIX での表示は、PIX がある環境の PIX キャプチャボタン（FR-DBG-08）で補う（任意。合否に入れない）。パスごとの時間の合計の判定は FR-DBG-03（合計がフレームの GPU 時間の ±10% 以内）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/GpuMarkers.h/.cpp` | `SDEngine::RenderHardwareInterface::GpuMarkers` | マーカーのラッパ。`Begin(CommandList&, std::string_view name)`、`End(CommandList&)`。WinPixEventRuntime の `PIXBeginEvent` に `"%.*s"` の書式で長さと先頭を渡す（毎フレーム一時的な `std::string` を作らない。D-ENG-42）。呼び出しを、テストのときだけでなくいつも CPU の記録（`GpuMarkerRecord`: Begin か End か、名前）に残し、`GetRecords()` で見せる。毎フレームの始めに `ClearRecords()` で空にして使い回す（確保しない。Render Graph 情報のデバッガ連携（FR-RG-06）でも使う） |
| RenderHardwareInterface | `RenderHardwareInterface/TimestampQuery.h/.cpp` | `SDEngine::RenderHardwareInterface::TimestampQuery` | タイムスタンプのクエリヒープと、フレーム・イン・フライトの数だけの読み戻し先。`Write(CommandList&, index)`、`Resolve(CommandList&, count)`、GPU が過ぎたフレームの値を読む `ReadTicks()`、`GetFrequency()`（`GetTimestampFrequency`） |
| RenderGraph | `RenderGraph/GpuTimer.h/.cpp` | `SDEngine::RenderGraph::GpuTimer` | `Create(RenderHardwareInterface::Device&, uint32_t frame_count)`。パスごとに前後 2 つのタイムスタンプの番号を割り当て、読み戻した値からパスの時間（ミリ秒、`double`）を求める。あわせて、フレームの最初と最後のタイムスタンプを `BeginFrame(CommandList&)`、`EndFrame(CommandList&)` で書く（`EndFrame` が解決 `Resolve` も記録する）。呼ぶのはフレームのコマンドリストを持つ側（Runtime.exe のメインループ、のちに RenderPipeline）で、`BeginFrame` はフレームの最初の命令の前、`EndFrame` は最後の命令（Present のためのバリアの後）に置く。タイムスタンプはフレーム・イン・フライトの数だけ遅れて読めるので、最新の読める値を持ち、`GetPassTimings()`（`std::span<const PassTiming>`: パスの名前、時間）と `GetFrameMilliseconds()`（フレームの最初と最後の差）で見せるだけにする。`GetTimingsFrame()` で、その値がどのフレームのものかを返す。Display Stats（FR-DBG-02）の GPU 時間と、パスごとの GPU 時間（FR-DBG-03）の (b) がこれを使う |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`（変える） | `Execute(TransientResourcePool&, RenderHardwareInterface::CommandList&, RenderHardwareInterface::GpuMarkers&, GpuTimer&)` | FR-RG-01 の `Execute` に、マーカーとタイマを渡す引数を足す（グラフは持たない。フレームを持つ側が 1 つずつ持ち、毎フレーム渡す）。実行するパスごとに、`execute` の前後で `GpuMarkers::Begin` / `End` とタイムスタンプを入れる（D-RG-04）。始まりのタイムスタンプとマーカーは、そのパスの前のバリア（FR-RG-02）より前に書き、バリアの時間もそのパスに含める（パスの時間の合計がフレームの時間から漏れないため。FR-DBG-03 の (b)）。カリングされたパスには入れない |

- WinPixEventRuntime の `pix3.h` と `USE_PIX` の定義は RenderHardwareInterface の `pch.h` に入れる（D-ENG-35）。`WinPixEventRuntime.dll` は exe の隣にコピーされる（[libraries](../../rules/libraries.md)）。
- パスの名前は、FR-RG-01 で決めた形（使い回すパスの枠の `std::string`。D-ENG-54）でグラフに持ち、マーカーにはそれを渡す。
- 記録とタイムスタンプの一覧は、毎フレーム使い回す（D-ENG-37）。

### 手順

1. RenderHardwareInterface の `pch.h` に PIX のヘッダを足し、`GpuMarkers` を作る。記録のテスト（下の 1）を先に書く。
2. `TimestampQuery` を作る。1 つのクリアの前後で 2 つの値を取り、差が 0 より大きいことを確かめる。
3. `GpuTimer` を作り、`RenderGraph::Execute()` の引数を足して、そこから呼ぶ。FR-RG-01〜04 のテストと `TestScenes.cpp`、`main.cpp` の `Execute` の呼び出しを、新しい引数に直す。フレームの最初と最後のタイムスタンプは、`main.cpp` と `TestScenes.cpp` のフレームの初めと終わりで `BeginFrame` / `EndFrame` を呼ぶ。
4. 受け入れ条件のテスト（下の 2）を通す。
5. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RenderHardwareInterface/`、`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderHardwareInterface/GpuMarkersTests.cpp（GPU のコマンドリストに記録するが、実行はしない）
TEST_CASE("GpuMarkers records Begin and End with the pass name")
{
    // Begin("Opaque")、End() を呼び、記録が {Begin "Opaque"}、{End} になる
}

TEST_CASE("ClearRecords reuses the storage without allocating")
{
    // 1 フレーム分を記録して ClearRecords() し、同じ数をもう 1 回記録するあいだ、テストの確保の数え上げ（FR-RG-01）が 0
}

// RenderGraph/PassMarkerAndTimestampTests.cpp（GPU。受け入れ条件 1、2）
TEST_CASE("markers and timestamps cover exactly the passes that are not culled")
{
    // FR-RG-03 のダミーパスを含む 4 パスのグラフを 1 フレーム描き、GPU の完了を待ってから読める値を取り込む
    // （GetTimingsFrame() が、描いたフレームの番号と等しいことを先に確かめる）
    const auto& records = markers.GetRecords();
    const auto begin_count = std::ranges::count(records, GpuMarkerKind::Begin, &GpuMarkerRecord::kind);
    const auto end_count = std::ranges::count(records, GpuMarkerKind::End, &GpuMarkerRecord::kind);
    CHECK(begin_count == end_count);

    std::set<std::string> marker_names;
    for (const auto& record : records)
    {
        if (record.kind == GpuMarkerKind::Begin)
        {
            marker_names.insert(record.name);
        }
    }
    CHECK(marker_names == NamesOfPassesNotCulled(graph.GetCompiledGraph()));  // 1

    const auto timings = timer.GetPassTimings();
    CHECK(static_cast<int64_t>(timings.size()) == begin_count);  // 2: パスの数が 1 と等しい
    for (const auto& timing : timings)
    {
        CHECK(timing.milliseconds > 0.0);
        CHECK(std::isfinite(timing.milliseconds));
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("the frame time spans from the first to the last timestamp of the frame")
{
    // timer.BeginFrame(list) → graph.Execute(pool, list, markers, timer) → timer.EndFrame(list) の 1 フレームを描き、
    // GetFrameMilliseconds() が 0 より大きく有限で、どのパスの時間よりも小さくない
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Begin と End の数、パス名の集合 | `PassMarkerAndTimestampTests` | doctest の結果（`Build/test-log.txt`） |
| 2. タイムスタンプの時間とパスの数 | 同じテスト | 同上 |
| マーカーの記録、使い回し | `GpuMarkersTests` | doctest の結果 |
| フレームの最初と最後のタイムスタンプ（FR-DBG-02、FR-DBG-03 が使う） | `PassMarkerAndTimestampTests` の「the frame time spans」 | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- PIX で見えることは合否に入れない。PIX がある環境では、利用者が不具合の調査で手動で見る（[40_検証](../../仕様書/品質/40_検証.md) §3.5）。

### 実装で確かめること

- とても短いパス（クリアだけ）で、2 つのタイムスタンプの差が 0 になることがあるか。0 になったら、受け入れ条件を変えずに、パスの中身と値を記録して報告する（[development-rules](../../development-rules.md) §2.2）。
- WinPixEventRuntime の `PIXBeginEvent` に `"%.*s"` の書式が使えるか（D-ENG-42 は対応していると書く）。使えなければ、準備のときに作ってパスの枠に持った `std::string` の `c_str()` を渡す。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- マーカーの CPU の記録は、テストのときだけでなくいつも取る。毎フレーム `ClearRecords()` で使い回すので確保は起きず、FR-RG-06 でも使える。
- 読み戻したパスの時間は、`GpuTimer` が最新の読める値を持ち、`GetPassTimings()` で見せるだけにする。Rendering Debugger への送り方は FR-DBG-03 のときに決める。
- （2026-11-23）`GpuMarkers` と `GpuTimer` は、フレームを持つ側が 1 つずつ持ち、`Execute()` の引数で渡す（`RenderGraph` はデバイスを持たないため。FR-RG-01 の決めたこと）。
- （2026-11-23）パスの始まりのタイムスタンプは、そのパスの前のバリアより前に書き、バリアの時間をパスに含める（パスごとの GPU 時間 FR-DBG-03 の「合計がフレームの差の ±10%」で、バリアの時間が漏れないため）。
- （2026-11-23）`GpuTimer` は、パスごとのタイムスタンプに加えて、フレームの最初と最後のタイムスタンプ（`BeginFrame` / `EndFrame`、`GetFrameMilliseconds()`）も取る。Display Stats（FR-DBG-02）の GPU 時間と、パスごとの GPU 時間（FR-DBG-03）の「フレームの最初と最後のタイムスタンプの差」に使うため。
