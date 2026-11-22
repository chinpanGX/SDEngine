# FR-DBG-03 パスごとの GPU 時間

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2 と注、3.2 節の D-RG-04、3.4 節の U-03（2））、[40_検証](../../仕様書/品質/40_検証.md) §3.5（性能の測り方、基準機でないとき、スキップの扱い）、決定記録、規約から作った。パスごとの PIX マーカーとタイムスタンプ（FR-RG-05。02 で作る）のタイムスタンプを使い、Rendering Debugger の登録の仕組み（FR-DBG-01）の「Render Graph」パネル（§4 の表）に出す。パスと時間の一覧の表示は、Render Graph Viewer（FR-DBG-04）と同じパネルに置く（S-07 の下の段）。

### 受け入れ条件（仕様書のまま）

`test_sponza`・1080p のヘッドレス実行で、最初の 120 フレームを捨て、続く 60 フレームの平均で、

1. (a) カリングされないすべてのパスに、0 より大きい有限の時間が出る。
2. (b) 全パスの時間の合計が、フレームの最初と最後のタイムスタンプの差と ±10% 以内（U-03-2）。
3. アダプタ名に RTX 3060 Ti が含まれないときは、数値を記録して SKIP と書く（PASS に数えない）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/PassTimings.h/.cpp` | `SDEngine::RenderGraph::PassTimingAverager` | FR-RG-05 で読み戻した 1 フレームのタイムスタンプ（パスごとの開始と終了、フレームの最初と最後）を受け取り、パスごとに直近 60 フレームの平均を出す。パスの集まりが変わったとき（グラフを組み直したとき）だけ入れ物を作り直し、同じグラフを回している間は確保しない（D-ENG-37） |
| RenderGraph | 同上 | `PassTiming`（構造体） | `name`、`average_milliseconds`、`is_culled`。カリングされたパスは時間を持たない |
| 置き場所は FR-DBG-01 の「確認したいこと」の 1 に従う | `RenderGraphPanel.cpp` | `RenderGraphPanel` | 「Render Graph」パネル。パスごとの GPU 時間（60 フレームの平均）の表と合計（S-07 の Pass timings）。表の値は `PassTimingAverager` から書く。Render Graph Viewer の部分は FR-DBG-04 で足す |
| 判定の実行 | 「確認したいこと」の 1 | — | `test_sponza` を 1080p で 180 フレーム描き、120 を捨て、続く 60 の平均で (a)(b) を判定する。アダプタ名を記録し、RTX 3060 Ti が含まれなければ数値を書いて SKIP |

- 平均は、捨てたあとの 60 フレームの各パスの時間の算術平均。(b) の「フレームの最初と最後のタイムスタンプの差」も、同じ 60 フレームの平均で比べる。
- 結果の行には、パスごとの平均、合計、フレームの差、比、アダプタ名を書く（SKIP のときも数値を残す。[40_検証](../../仕様書/品質/40_検証.md) §3.5）。

### 手順

1. `PassTimingAverager` のテストを、合成したタイムスタンプで先に書き（下の 1、2）、実装する。
2. FR-RG-05 の読み戻しから `PassTimingAverager` に値を入れる。
3. `RenderGraphPanel` を作り、パスの時間の表を出す。
4. 判定の実行（「確認したいこと」の 1）を作り、`RunTests.bat` から呼ぶ（下の 3）。
5. `Tests\RunTests.bat` を Debug と Release で回す。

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

// 3（受け入れ条件 1〜3）。実行の形は「確認したいこと」の 1 で決める
TEST_CASE("test_sponza at 1080p reports a positive time for every pass and a total within 10 percent")
{
    const auto result = RunSponzaTiming({.width = 1920, .height = 1080, .discard = 120, .average = 60});
    RecordToTestLog(result);                                    // 数値はいつも記録する
    if (result.adapter_name.find("RTX 3060 Ti") == std::string::npos)
    {
        SkipWithReason("not the reference GPU: " + result.adapter_name);   // PASS に数えない
        return;
    }
    for (const auto& pass : result.passes)
    {
        if (!pass.is_culled)
        {
            CHECK(std::isfinite(pass.average_milliseconds));
            CHECK(pass.average_milliseconds > 0.0);
        }
    }
    CHECK(std::abs(result.total_milliseconds / result.frame_milliseconds - 1.0) <= 0.10);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- ±10% を守れないときは、閾値を変えずに要件を保留にして数値を報告する（直すか最適化するかは利用者が決める。U-03-2、[development-rules](../../development-rules.md) §2.2）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. (a) 全パスに正の有限の時間 | 上の 3 | `Build/test-results.txt` の行と、`Build/test-log.txt` のパスごとの数値 |
| 2. (b) 合計とフレームの差が ±10% | 上の 3 | 同上（合計、差、比） |
| 3. 基準機でないときは SKIP | 上の 3 の SKIP の分かれ道。`RunTests.bat` が SKIP を PASS と別に数えて出す | `Build/test-results.txt` の SKIP の行と理由 |
| 平均の計算 | `PassTimingTests` の 1、2 | `Build/test-log.txt` |

### 実装で確かめること

- 1080p の描画先を、ウィンドウ無しで作って描けるか（FR-RHI-01 のヘッドレスの描画先と同じ作り）。
- 案 A（doctest）にしたときの SKIP の出し方。doctest には実行中に SKIP にする仕組みが無いので、SKIP の行を `Build/test-results.txt` に書く方法（ログの決まった行を `RunTests.bat` が数えるなど）を確かめる。
- タイムスタンプの周波数（`GetTimestampFrequency`）と、パスの間のバリアの時間が、合計とフレームの差のずれにどれだけ効くか。ずれの中身を記録する。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **判定をどこで実行するか。** 案 A: doctest の GPU のテスト（FR-RHI-01 の D-TST-08 と同じ形）。案 B: ヘッドレス実行の CLI（FR-TST-01）に、パスごとの時間を書き出す引数を足し、`RunTests.bat` が結果を読む。おすすめは B（受け入れ条件が「ヘッドレス実行」と書き、`test_sponza` のシーンを CLI で開く形にそろう）。足す引数の名前と書き出す形は、決まってから書く。
2. **03 の時点で `test_sponza` を描けるか。** `test_sponza` は「総合（影・IBL・GI・PP）」のテストシーンで、シーンの保存と読み込み（FR-EDT-09）と描画データの取り出し（FR-ECS-04）はどちらも 05 で作る。03 で使えるのは、glTF メッシュの簡易描画（FR-RHI-06）の経路で Sponza を描く形だけ。案: 03 では、FR-RHI-06 の経路を Render Graph のパスで描いた Sponza を `test_sponza` として判定し、パスが増えるまとまりごとに測り直す。この経路が Render Graph のパスになっていないなら、この要件を保留にする。
