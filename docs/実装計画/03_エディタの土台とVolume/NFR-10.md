# NFR-10 値変更から Scene View 反映までの遅延

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2 と注、U-03-2）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.2 節の Q-EDT-03、Q-EDT-18 と 3.4 節の「非機能の測り方」、決定記録（D-EDT-16、D-TST-09、D-TST-10、D-ENG-52、D-ENG-59）、規約から作った。エディタとランタイムのプロセス分離（FR-EDT-01）、編集結果とランタイム応答のやり取り（FR-EDT-03）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、内蔵プリミティブ（FR-PLC-03）、ランタイム画像の Scene View 表示（FR-SV-01）の上で測る。

D-PH-14 の並べ替えで、描画データの受け渡し（FR-ECS-04）はこの要件より前になった。プロパティの変更が絵に出るので、この要件は保留にせず、03 の最後で測る。

### 受け入れ条件（仕様書のまま）

1. 同じ PC で、値を変えてから Scene View に出るまでの遅れの中央値が 2 フレーム以内。
2. 測り方: ランタイムが、プロパティ変更のメッセージを受けたフレーム番号 N0 と、その変更を反映した画像を Present したフレーム番号 N1 を記録する。100 回測り、N1 − N0 の中央値が 2 以下。
3. 反映は、読み戻した画素の変化で確かめる。画面に出る時刻（スキャンアウト）は測らず、Present までを測る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| EditorLink | `Runtime/EditorLink/LatencyProbe.h/.cpp` | `LatencyProbe`（名前空間は EditorLink のほかのクラスに合わせる） | 測るときだけ有効にする。プロパティ変更（`SetFields`）を反映したフレーム番号 N0 を、命令の `seq` と一緒に覚える。毎フレーム、Present の前に Scene View の描画先の決まった画素を読み戻し用のバッファにコピーし、読み戻しが済んだら、その画素が変更前の色から変わった最初のフレームを N1 とする。入れ物は 100 回分を先に確保しておく（毎フレームは確保しない。D-ENG-37）。EditorLink に置くのは、メッセージの適用と同じライブラリで、doctest からリンクできるため（D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/main.cpp`、`CommandLine.cpp`（変える） | `--measure-latency <出力>` | 起動の引数（D-EDT-16）。受けたら `LatencyProbe` を有効にし、100 組の N0、N1 を、終わったときに出力のファイル（JSON）に書く。命令の反映はフレームの先頭でまとめて行う（Q-EDT-03）。N0 は、その命令を反映したフレームの番号 |
| RenderHardwareInterface | FR-RHI-01 の `ReadbackBuffer` を使う | — | 1 画素だけを読む。GPU の待ちでフレームを止めない（読み戻しは数フレーム遅れて済めばよい。N1 は、その画素を描いたフレームの番号で記録する） |
| テストシーン | `Tests/Scenes/latency_cube.scene` | — | FR-ECS-06 のシーンのファイル（YAML）。カメラと、内蔵プリミティブの Cube（FR-PLC-03）が 1 つ。Cube の Position を 2 つの値で切り替えると、決まった画素が Cube と背景のあいだで変わる位置にする（D-TST-09） |
| 判定 | `Tests/Editor.UiTests/Latency/SceneViewLatencyTests.cs` | `SceneViewLatencyTests` | プロセスをまたぐ統合テスト（D-TST-09）。エディタの代わりに命令を送る側。GPU と Debug Layer を有効にした Runtime.exe を `--measure-latency` 付きで起動し（`--null-render` では絵が出ないため。D-TST-10）、上のシーンを全体送信（FR-EDT-14）で送ってから、Cube の Transform の Position の `SetFields` を 100 回送る。出力の 100 組から N1 − N0 の中央値を出し、2 以下かを判定する。GPU が使えない環境では理由を付けて SKIP |

- 遅れの中身（受け取り → 反映 → 描画 → Present）は、FR-EDT-03 の命令の流れのままにする。測るための近道を作らない。新しいメッセージは足さない。
- 測るときも、Debug Layer のエラーと警告が 0 であること（NFR-02）。
- 変える値は Transform の Position にする。描画データの受け渡し（FR-ECS-04）が 03 で絵に出せる値で、「プロパティ変更のメッセージ」（`SetFields`）の経路そのものを通る。

### 手順

1. `LatencyProbe` の、N0 と N1 の記録と中央値の計算を、合成した値で先にテストする（下の 1）。
2. Runtime.exe に `--measure-latency <出力>` を足し、FR-SV-01 の Scene View につないだ状態で、1 回の変更の N0 と N1 が記録されることを確かめる。
3. `Tests/Scenes/latency_cube.scene` を作り、読み戻す画素の位置を決める（Cube を置いたときと外したときで色が変わる画素）。
4. 100 回の測定と判定を作り（下の 2）、`RunTests.bat` から回す。
5. 中央値が 2 を超えたら、閾値を変えずに要件を保留にし、100 回の値と内訳を報告する（直すか最適化するかは利用者が決める。41 の注、U-03-2、[development-rules](../../development-rules.md) §2.2）。

### テストコード

```cpp
// Tests/Runtime.Tests/EditorLink/LatencyProbeTests.cpp（1）
TEST_CASE("LatencyProbe pairs each change with the first presented frame that shows it")
{
    LatencyProbe probe(/*capacity=*/100);
    probe.OnChangeApplied(/*seq=*/1, /*frame=*/10);
    probe.OnPixelRead(/*frame=*/10, /*changed_from_before=*/false);
    probe.OnPixelRead(/*frame=*/11, /*changed_from_before=*/true);
    REQUIRE(probe.GetSamples().size() == 1);
    CHECK(probe.GetSamples()[0].delay_frames == 1);
}

TEST_CASE("the median of the delays is computed over all samples")
{
    // 遅れが {1, 2, 2, 3} → 中央値 2。{0, 1, 5} → 1
}
```

```csharp
// Tests/Editor.UiTests/Latency/SceneViewLatencyTests.cs（2。受け入れ条件 1〜3）
[Fact]
public void Median_delay_from_set_fields_to_present_is_at_most_two_frames()
{
    using var runtime = RuntimeProcess.StartWithGpu("--measure-latency", output);   // GPU が無ければ理由付きの SKIP
    var link = runtime.ConnectAsEditor();
    link.SendFullScene(TestScenes.Load("Tests/Scenes/latency_cube.scene"));
    for (int i = 0; i < 100; ++i)
    {
        link.SetFields(cube, "Transform", "localPosition", (i % 2 == 0) ? PositionA : PositionB);
        link.WaitUntilApplied();                     // 前の変更が反映されたのを待ってから次を送る
    }
    var samples = LatencyOutput.Read(output);         // 100 組の N0、N1
    TestLog.Write(samples);                           // 100 個の値をすべて記録する（U-03-2）
    Assert.Equal(100, samples.Count);
    Assert.True(Median(samples.Select(s => s.N1 - s.N0)) <= 2);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 結果の行: 中央値、最小、最大。100 個の値は `Build/test-log.txt` に書く。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 中央値が 2 フレーム以内 | 上の 2 の 100 回の測定（GPU を使う統合テスト。D-TST-10） | `Build/test-results.txt` の行（中央値）と、`Build/test-log.txt` の 100 個の値。GPU が無くて SKIP のときは、その理由の行 |
| 2. N0 と N1 の記録の仕方 | `LatencyProbeTests` | `Build/test-log.txt` の doctest の結果 |
| 3. 読み戻した画素で確かめる | `LatencyProbe` が読み戻しで N1 を決める（上の 2 の中） | 同上 |

### 実装で確かめること

- 1 画素の読み戻しを毎フレーム入れても、フレームの時間が目に見えて増えないか（測る間だけ有効にするので、ふだんの性能には効かない）。
- フレーム・イン・フライト（FR-RHI-03）の数で、N1 − N0 がいくつになるか。Present を呼んだフレームの番号を N1 にする（スキャンアウトは測らない）。
- 統合テストの中で、Scene View の描画先（エディタに埋め込むウィンドウ）を、エディタ無しで作れるか。作れなければ、Editor.exe も起動して埋め込んだ状態で測り、その形を記録する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 測るのは描画データの取り出し（FR-ECS-04）のあと（案 A）。D-PH-14 で FR-ECS-04 がこの要件より前になったので、保留にせず、03 の中でプロパティ変更（`SetFields`）の経路で測る。
2. 測る機能は Runtime.exe の起動の引数 `--measure-latency <出力ファイル>`（D-EDT-16）で有効にし、100 組の N0、N1 を書き出す。命令を送る側は、プロセスをまたぐ統合テスト（`Tests/Editor.UiTests/`。D-TST-09）にし、GPU を使うランタイムを起動する（D-TST-10）。新しいメッセージは足さない。
