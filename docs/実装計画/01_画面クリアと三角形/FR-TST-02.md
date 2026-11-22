# FR-TST-02 C++ の単体テスト

| 項目 | 内容 |
|---|---|
| まとまり | [01 画面クリアと三角形](../01_画面クリアと三角形.md) |
| 仕様書 | [40_検証](../../仕様書/品質/40_検証.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[40_検証](../../仕様書/品質/40_検証.md) §2、§3.1、§3.2）、[build-and-test](../../rules/build-and-test.md)、[project-structure](../../project-structure.md)、D-PH-14 から作った。ほかの要件（このまとまりの FR-RHI-01 から）のテストがこれを使うので、作る順番の最初に置く（D-PH-14）。

### 受け入れ条件（仕様書のまま）

1. `RunTests.bat` から実行される。

### 作るファイルとクラス

今あるもの（2026-11-22 の時点）:

- `Tests/Runtime.Tests/`: doctest（v2.5.3）の exe。`main.cpp` が `SDEngine::InstallTerminateHandler()`、`SDEngine::InstallOutOfMemoryHandler()`、コンソールのコードページの設定と戻しを行う（D-ENG-24、D-ENG-49、D-ENG-50）。
- `Tests/RunTests.bat` の L1 の行「L1 C++ unit tests (doctest)」。C++ のビルドが失敗したときは、古い exe を回さずに SKIP にする。
- わざと壊したテストで FAIL と終了コード 1 になることは、2026-11-20 に確かめてある（[project-structure](../../project-structure.md) §7 の 4）。

受け入れ条件は今あるもので満たしているので、新しく作るものはテストのフォルダ分けだけにし、手順 2〜3 の動作検証で「検証済み」にする。足りない点が見つかったときだけ直す（決めたことの 1）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| テスト | `Tests/Runtime.Tests/Core/` | — | 今ある Core のテスト（`Tests/Runtime.Tests/` の直下の `Core*Tests.cpp`、`BuildSettingsTests.cpp`）を移す。02 の非同期処理のテスト（`TaskTests.cpp` など。FR-TASK-01〜04）もここに置く |
| テスト | `Tests/Runtime.Tests/Common/` | `SDEngine::Tests` の補助 | 今ある `ChildProcess.h/.cpp` を移す。複数のライブラリのテストで使う補助（FR-RHI-02 の `ReferenceRasterizer`、FR-TASK-02 の `PumpMainThreadUntil`、FR-TST-05 の許容値を読む関数）もここに置く |
| テスト | `Tests/Runtime.Tests/Runtime.Tests.vcxproj`（変える） | — | 移したファイルのパスを直す。ライブラリごとのフォルダ（`RenderHardwareInterface/`、`Asset/`、`RenderGraph/`、`RenderPipeline/` など）と参照するライブラリは、そのテストを足す要件のときに足す |
| テスト | `Tests/RunTests.bat` | L1 の行 | 今のまま。変えない |

- doctest の exe は 1 つのままにする。L0 の行に出るビルドの時間（D-ENG-36）を見て、遅くなったら分けるかを決める（決めたことの 2）。

### 手順

1. テストをライブラリごとのフォルダに分ける（上の表の `Core/` と `Common/`。FR-RHI-01 の決めたことの 4）。移したあと、Debug と Release でビルドが通り、テストケースの数が移す前と同じことを確かめる。
2. `Tests\RunTests.bat Debug` と `Tests\RunTests.bat Release` を実行し、L1 の行が PASS になることと、doctest の要約（テストケースの数と失敗の数）が `Build/test-log.txt` に出ることを確かめる。
3. 一時的に失敗する `TEST_CASE` を足し、L1 の行と最後の `RESULT` が FAIL、終了コードが 1 になることを確かめてから、そのテストを消す（コミットしない）。仕組みの確認のためで、検証の失敗を直すためのテストの削除ではない（[development-rules](../../development-rules.md) §2.2）。
4. まとまりのファイルの状態を書き換える。

### テストコード（`Tests/Runtime.Tests/Core/`）

```cpp
// Core/RunTestsFailureCheck.cpp（手順 3 だけで使う。確かめたら消し、コミットしない）
TEST_CASE("RunTests reports a failing doctest case as FAIL")
{
    CHECK(1 == 2);
}
```

- 非同期処理のテストは、各要件（FR-TASK-01〜04。02）の作業の計画に書く。ここでは置き場所だけを決める。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `RunTests.bat` から実行される | Debug と Release で `Tests\RunTests.bat` を実行する | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の PASS の行、`Build/test-log.txt` の doctest の要約 |
| 失敗したテストが FAIL になる | 手順 3 | 一時的な失敗のテストを入れたときの `Build/test-results.txt` の FAIL の行と終了コード 1（報告に書き写す） |
| フォルダ分けでテストが抜けていない | 手順 1 の前後のテストケースの数 | `Build/test-log.txt` の doctest の要約（前後の 2 回分を報告に書き写す） |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- Debug と Release で、doctest のテストケースの数が同じか（構成によってテストが抜けていないか）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件は今の `Runtime.Tests` と `RunTests.bat` の L1 の行で満たしているので、新しく作るものは無く、手順 2〜3 の動作検証で「検証済み」にする。足りない点が見つかったときだけ直す。D-PH-14 でこの要件が FR-RHI-01 より前になったので、テストのフォルダ分け（FR-RHI-01 の決めたことの 4）は、この要件の手順 1 で行う。
2. doctest の exe は 1 つのままにする。L0 の行に出るビルドの時間を見て、遅くなったら分けるかを決める。
