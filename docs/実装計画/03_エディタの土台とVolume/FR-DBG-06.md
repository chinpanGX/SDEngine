# FR-DBG-06 Volume デバッグパネル

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、3.5 節、S-08）、[13_Volume](../../仕様書/描画/13_Volume.md)、決定記録（D-EDT-32 (3)）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 表示の値が VolumeManager の CPU テストの期待値と一致する。

### 作るファイルとクラス（名前と役割だけ）

パネルの定義と値は、登録の仕組み（FR-DBG-01）の 2 層で渡す（定義は `DebugGetPanels`、値は `DebugSubscribe` したときだけ `DebugValues`。3.5 節）。エディタ側は FR-DBG-01 の組み立てをそのまま使い、パネル専用の C# のファイルは足さない。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `Volume/VolumeBlendTrace.h/.cpp` | `VolumeBlendTrace` | `VolumeManager` のブレンドの途中を記録する: 適用した Volume ごとの t（Influence）、パラメータごとの Default（ブレンドの手順 1 のあとの値。既定値を Default Profile で上書きしたもの）、各 Volume の値と override、最終値。パネルを購読しているときだけ記録し、バッファは使い回す（NFR-11）。Default Profile が無いときは、パネルに `null` を渡す（D-EDT-32 (3)） |
| RenderPipeline | `Debug/VolumeDebugPanel.h/.cpp` | `VolumeDebugPanel` | C++ のマクロで自己登録するパネル（D-EDT-09）。ウィジェット（Q-DBG-01）: Camera と Component の enum、Volume の表（Name、Mode、Priority、Weight、Influence。Volume Mask を通り t > 0 のものだけを適用順に。Name は Volume の `Guid` から引く）、パラメータの表（`parameter`、`source`、`value`、`override` の 4 列で 1 行に 1 つの値。パラメータごとに Default、各 Volume、Result の順に行を並べる）。S-08 とその注の並び（D-EDT-32 (3)） |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | カメラの一覧と Volume の名前 | ECS のカメラ（Tag が MainCamera のものを先頭）と、Volume の `Guid` から引いたエンティティ名を `RenderScene` に載せる（D-EDT-32 (3)）。Camera の候補には「Scene View」（EditorLink のビューのカメラ。D-ENG-52）を足し、その Volume Mask は全 Layer にする |
| Runtime.Tests | `RenderPipeline/VolumeDebugPanelTests.cpp` | doctest | `test_volume_blend`（D-TST-05）と同じ配置で、パネルの値が Volume のコア（FR-VOL-01）の CPU テストの期待値と一致する |
| Editor.Tests | `Debugger/VolumeDebugPanelViewModelTests.cs`（D-ENG-52） | xUnit | 届いた値から組み立てた表の ViewModel が同じ値を持ち（パラメータの表は `parameter`、`source`、`value`、`override` の 4 列で 1 行 1 値）、表示の文字列が小数 3 桁に丸められる |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 表示の値が CPU テストの期待値と一致 | `VolumeDebugPanelTests`: S-08 の例の数値（Global Volume の t = 1、Hall_Box の t = 0.36、0.6 と 1.2 から 0.816、0.7 と 0.9 から 0.772）を、ダミーのオーバーライドの float のパラメータで再現した配置で、`DebugValues` の数値（Influence、各 Volume の値と override、Result）を期待値と 1e-5 以内で比べる。パラメータの表は 1 行 1 値で、たとえば Intensity は `parameter` が Intensity の 4 行（`source` が Default、Global Volume、Hall_Box、Result の順に、`value` が 0.0、0.6、1.2、0.816。各 Volume の行の `override` はその Volume の override）になる。Volume の名前は `Guid` から引いた名前（Global Volume、Hall_Box）になる。Default Profile が無い配置では、パネルに `null` が渡る（D-EDT-32 (3)）。`VolumeDebugPanelViewModelTests`: 同じ値が ViewModel の 4 列の表に入る | `Build/test-log.txt` の doctest と xUnit の結果 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）、テスト用ダミーオーバーライド（FR-VOL-03。表に出すコンポーネント）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- Rendering Debugger の登録の仕組み（FR-DBG-01）
- エディタとランタイムのプロセス分離（FR-EDT-01）、編集結果とランタイム応答のやり取り（FR-EDT-03）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Camera の候補: ECS のカメラ（Tag が MainCamera のものを先頭）と「Scene View」。Scene View のカメラの Volume Mask は全 Layer とする。
2. Default の列: ブレンドの手順 1 のあとの値（既定値を Default Profile で上書きしたもの）を出す。
3. 上の表の範囲: S-08 と同じく、Volume Mask を通り、t > 0 のもの（影響しているもの）だけを適用順に出す。
4. 精度: テストは `DebugValues` の数値で比べ（1e-5）、画面の表示は S-08 と同じく小数 3 桁に丸める。
