# FR-DBG-03 パスごとの GPU 時間

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2 と注、3.2 節の D-RG-04、3.4 節の U-03（2））、[40_検証](../../仕様書/品質/40_検証.md) §3.5（性能の測り方、基準機でないとき、スキップの扱い）、決定記録、規約から作った。パスごとの PIX マーカーとタイムスタンプ（FR-RG-05。02 で作る）のタイムスタンプを使い、Rendering Debugger の「Render Graph」パネル（§4 の表）に出す。パネルは、表で先にある Render Graph Viewer（FR-DBG-04）が `RenderGraphPanel` として作ってある。ここでは、そのパネルにパスと時間の一覧（S-07 の下の段の Pass timings）を足す。

判定は、ヘッドレス実行の CLI（FR-TST-01。01 で作る）で `test_sponza`（FR-RHI-06 で作ったテストシーン）を描いて行う。FR-ECS-04 の `RenderScene` の経路を使い、この要件で `RenderEcsScene` を Render Graph のパスに載せ替えてから測る。

### 受け入れ条件（仕様書のまま）

`test_sponza`・1080p のヘッドレス実行で、最初の 120 フレームを捨て、続く 60 フレームの平均で、

1. (a) カリングされないすべてのパスに、0 より大きい有限の時間が出る。
2. (b) 全パスの時間の合計が、フレームの最初と最後のタイムスタンプの差と ±10% 以内（U-03-2）。
3. アダプタ名に RTX Spark N1X が含まれないときは、数値を記録して SKIP と書く（PASS に数えない）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/PassTimingAverager.h/.cpp` | `SDEngine::RenderGraph::PassTimingAverager` | FR-RG-05 の `GpuTimer` が読み戻した 1 フレームの値（`GetPassTimings()` のパスごとの時間と、`GetFrameMilliseconds()` のフレームの最初と最後のタイムスタンプの差。`GetTimingsFrame()` が新しくなったときだけ）を受け取り、パスごとに直近 60 フレームの平均を出す。パスの集まりが変わったとき（グラフを組み直したとき）だけ入れ物を作り直し、同じグラフを回している間は確保しない（D-ENG-37） |
| RenderGraph | 同上 | `PassTimingAverage`（構造体） | `name`、`average_milliseconds`、`is_culled`。カリングされたパスは時間を持たない。FR-RG-05 の `PassTiming`（1 フレームのパスの名前と時間）と同じ名前空間にあるので、別の名前にする |
| RenderGraph | 同上 | `SDEngine::RenderGraph::JudgePassTimings(result, adapter_name)` | (a)(b) と基準機の判定。結果は `Pass`、`Fail`、`Skip` と理由。判定を関数に分け、doctest で答えの分かっている値から確かめる |
| RenderGraph | `RenderGraph/RenderGraphPanel.cpp`（FR-DBG-04 で作ったものに足す） | `RenderGraphPanel` | パスごとの GPU 時間（60 フレームの平均）の表（`Table`）と合計（S-07 の Pass timings）を足す。値は `PassTimingAverager` から書く |
| Runtime.exe | `Runtime/Runtime/CommandLine.cpp`、`main.cpp`（変える） | `--pass-timings <出力>`、`--resolution <幅>x<高さ>` | FR-TST-01 のヘッドレス実行に足す引数（下の注）。`--pass-timings` を受けたら、最初の 120 フレームを捨てた残りのフレームの平均（`--frames 180` で 60 フレーム。NFR-07 の決めたこと 5。D-PH-37）を `PassTimingAverager` で出し、パスごとの平均、合計、フレームの差、比、アダプタ名、`JudgePassTimings` の結果を JSON に書く |
| テストの実行 | `Tests/RunTests.bat`（変える） | 「L2 pass GPU timings」の行 | `Runtime.exe --scene test_sponza --resolution 1920x1080 --frames 180 --pass-timings Build/pass_timings.json` を実行し、JSON の結果を PowerShell で読んで PASS / FAIL / SKIP の行を書く。SKIP のときも数値と理由を残す。Sponza が無いとき（`Tools/GetSponza.ps1` で取っていない）は、理由を付けて SKIP（D-TST-09） |

- 平均は、捨てたあとの 60 フレームの各パスの時間の算術平均。(b) の「フレームの最初と最後のタイムスタンプの差」も、同じ 60 フレームの平均で比べる。
- 結果の行には、パスごとの平均、合計、フレームの差、比、アダプタ名を書く（SKIP のときも数値を残す。[40_検証](../../仕様書/品質/40_検証.md) §3.5）。
- **足す引数は仕様書の一覧に無い。** `--pass-timings` と `--resolution` は、40_検証 の FR-TST-01 の注の引数の一覧（D-EDT-16）に無いので、仕様書に足してから作る。性能目標（NFR-07）の GPU フレーム時間を測る指定と同じ引数にそろえる。
- `test_sponza` は 03 の時点の Render Graph のパス（描画データの受け渡しの経路）で判定し、パスが増えるまとまりごとに測り直す。

### 手順

- `RenderEcsScene` を Render Graph のパスに載せ替え、読み戻しの複写をフレーム最後のタイムスタンプの後に置く。既存の `test_sponza` の画像が許容値内で一致することを確かめる（542ed07）。

1. `PassTimingAverager` と `JudgePassTimings` のテストを、合成したタイムスタンプで先に書き（下の 1〜3）、実装する。
2. FR-RG-05 の読み戻しから `PassTimingAverager` に値を入れる。
3. FR-DBG-04 の `RenderGraphPanel` に、パスの時間の表を足す。
4. 40_検証 の引数の一覧に `--pass-timings` と `--resolution` が足されたことを確かめてから、Runtime.exe に引数を足す。
5. `RunTests.bat` に「L2 pass GPU timings」の行を足す（下の 4）。
6. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderGraph/PassTimingTests.cpp
TEST_CASE("PassTimingAverager averages each pass over the last 60 frames")              // 1
{
    SDEngine::RenderGraph::PassTimingAverager averager(/*window=*/60);
    averager.SetPasses({"Depth", "Lit"}, /*culled=*/{"Unused"});
    for (uint32_t frame = 0; frame < 120; ++frame)
    {
        const double depth = (frame < 60) ? 9.0 : 1.0;   // 窓から外れた古い値は平均に入らない
        averager.AddFrame({{"Depth", depth}, {"Lit", 2.0}}, /*frame_milliseconds=*/depth + 2.0);
    }
    CHECK(averager.Get("Depth").average_milliseconds == doctest::Approx(1.0));
    CHECK(averager.Get("Lit").average_milliseconds == doctest::Approx(2.0));
    CHECK(averager.Get("Unused").is_culled);
}

TEST_CASE("PassTimingAverager reports the frame time from the first and last timestamps")  // 2
{
    // 合計とフレームの差の比を出す関数を、答えの分かっている値（合計 3.0 ms、差 3.2 ms）で確かめる
}

TEST_CASE("JudgePassTimings checks (a), (b) and the reference GPU")                        // 3
{
    const auto good = PassTimingFixture::Result({{"Depth", 1.0}, {"Lit", 2.0}}, /*frame=*/3.2);
    CHECK(JudgePassTimings(good, "NVIDIA RTX Spark N1X (6144-core Blackwell RTX GPU)").kind == JudgeKind::Pass);
    CHECK(JudgePassTimings(good, "Some Other GPU").kind == JudgeKind::Skip);             // 数値は残す
    const auto zero = PassTimingFixture::Result({{"Depth", 0.0}, {"Lit", 2.0}}, /*frame=*/2.0);
    CHECK(JudgePassTimings(zero, "NVIDIA RTX Spark N1X (6144-core Blackwell RTX GPU)").kind == JudgeKind::Fail);  // (a)
    const auto off = PassTimingFixture::Result({{"Depth", 1.0}, {"Lit", 2.0}}, /*frame=*/4.0);
    CHECK(JudgePassTimings(off, "NVIDIA RTX Spark N1X (6144-core Blackwell RTX GPU)").kind == JudgeKind::Fail);   // (b) 25% ずれ
}
```

```text
4. RunTests.bat の L2（受け入れ条件 1〜3）:
   Runtime.exe --scene test_sponza --resolution 1920x1080 --frames 180 --pass-timings Build/pass_timings.json
   - JSON の result が pass なら [PASS]、fail なら [FAIL]、skip なら [SKIP] と理由（アダプタ名）を書く。
   - パスごとの平均、合計、フレームの差、比、アダプタ名は、どの場合も Build/test-log.txt に書く。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- ±10% を守れないときは、閾値を変えない（[development-rules](../../development-rules.md) §2.2）。パスの時間は、FR-RG-05 の決めたことのとおり、そのパスの前のバリアを含めて測る（バリアの時間が合計から漏れないため）。それでも越えたら、ずれの中身（パスの間の空き、Present の前のバリア）を `Build/test-log.txt` に記録し、状態を「実装済み・未検証」のままにして、依存しない次の要件へ進む（[development-rules](../../development-rules.md) §2 の表の「同じ失敗が 3 回続いた」と同じ扱い。U-03-2）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. (a) 全パスに正の有限の時間 | 上の 4（判定の中身は 3） | `Build/test-results.txt` の行と、`Build/test-log.txt` のパスごとの数値 |
| 2. (b) 合計とフレームの差が ±10% | 上の 4 | 同上（合計、差、比） |
| 3. 基準機でないときは SKIP | 上の 3 の Skip の分かれ道と、4 の `[SKIP]` の行。`RunTests.bat` が SKIP を PASS と別に数えて出す | `Build/test-results.txt` の SKIP の行と理由 |
| 平均の計算 | `PassTimingTests` の 1、2 | `Build/test-log.txt` |

### 先に要るもの

- 「パスごとの PIX マーカーとタイムスタンプ」（FR-RG-05。02）: パスごとの時間と、フレームの最初と最後のタイムスタンプ（`GpuTimer`）。
- 「glTF メッシュの簡易描画」（FR-RHI-06。02）: `test_sponza`、`Tools/GetSponza.ps1`、Sponza が無いときの SKIP。
- 「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01）: ヘッドレス実行と `RunTests.bat` の L2。
- 「ECS から RenderGraph への描画データ受け渡し」（FR-ECS-04。03）: `RenderScene` と `RenderEcsScene` の描画経路。
- 「Render Graph Viewer」（FR-DBG-04。03）: 時間の表を足す `RenderGraphPanel`。

### 実装で確かめること

- 1080p の描画先を、ウィンドウ無しで作って描けるか（FR-TST-01 のヘッドレスの描画先と同じ作り）。
- タイムスタンプの周波数（`GetTimestampFrequency`）と、パスの間のバリアの時間が、合計とフレームの差のずれにどれだけ効くか。ずれの中身を記録する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 判定は、ヘッドレス実行の CLI（FR-TST-01）にパスごとの時間を書き出す引数を足し、`RunTests.bat` が結果を読む形（案 B）。受け入れ条件の「ヘッドレス実行」と、`test_sponza` を CLI で開く形にそろう。引数は `--pass-timings <出力>` と `--resolution <幅>x<高さ>`（仕様書の一覧に足す。上の注）。
2. `test_sponza` は、FR-RHI-06 の経路の Sponza を Render Graph のパスで描いたものを判定し、パスが増えるまとまりごとに測り直す。FR-ECS-04 の経路をこの要件で Render Graph のパスに載せ替える。
3. （2026-11-23）平均の結果の構造体は `PassTimingAverage`、ファイルは `PassTimingAverager.h/.cpp` にする（FR-RG-05 の `PassTiming` と名前がぶつかるため）。「フレームの最初と最後のタイムスタンプの差」は、FR-RG-05 の `GpuTimer::GetFrameMilliseconds()`（フレームの最初と最後に書くタイムスタンプ）を使う。
4. （2026-11-23。利用者の判断を待たずに決めた）±10% を守れないときの扱いは、利用者に聞かずに、上の注のとおり閾値を変えずに記録し、「実装済み・未検証」のまま次へ進む。前に書いた「直すか最適化するかは利用者が決める」は取りやめた。
