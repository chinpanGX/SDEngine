# FR-DBG-06 Volume デバッグパネル

| 項目 | 内容 |
|---|---|
| まとまり | [04 Volume のコアと Inspector](../04_VolumeのコアとInspector.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、3.5 節、S-08）、[13_Volume](../../仕様書/描画/13_Volume.md)、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 表示の値が VolumeManager の CPU テストの期待値と一致する。

### 作るファイルとクラス（名前と役割だけ）

パネルの定義と値は、登録の仕組み（FR-DBG-01）の 2 層で渡す（定義は `DebugGetPanels`、値は `DebugSubscribe` したときだけ `DebugValues`。3.5 節）。エディタ側は FR-DBG-01 の組み立てをそのまま使い、パネル専用の C# のファイルは足さない。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline（案。[FR-VOL-01](FR-VOL-01.md) の確認したいこと 1） | `Volume/VolumeBlendTrace.h/.cpp` | `VolumeBlendTrace` | `VolumeManager` のブレンドの途中を記録する: 適用した Volume ごとの t（Influence）、パラメータごとの既定値、各 Volume の値と override、最終値。パネルを購読しているときだけ記録し、バッファは使い回す（NFR-11） |
| RenderPipeline（案） | `Debug/VolumeDebugPanel.h/.cpp` | `VolumeDebugPanel` | C++ のマクロで自己登録するパネル（D-EDT-09）。ウィジェット（Q-DBG-01）: Camera と Component の enum、Volume の表（Name、Mode、Priority、Weight、Influence）、パラメータの表（Default、各 Volume、Result）。S-08 の並び |
| Runtime.exe | `Runtime/Runtime/` | カメラの一覧と Volume の名前 | ECS のカメラとエンティティ名を、Scene に依存しない形でパネルに渡す |
| Runtime.Tests | `RenderPipeline/VolumeDebugPanelTests.cpp` | doctest | `test_volume_blend`（D-TST-05）と同じ配置で、パネルの値が Volume のコア（FR-VOL-01）の CPU テストの期待値と一致する |
| Editor.Tests | `RenderingDebugger/VolumeDebugPanelViewModelTests.cs` | xUnit | 届いた値から組み立てた表の ViewModel が同じ値を持つ |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 表示の値が CPU テストの期待値と一致 | `VolumeDebugPanelTests`: S-08 の例の数値（Global Volume の t = 1、Hall_Box の t = 0.36、0.6 と 1.2 から 0.816、0.7 と 0.9 から 0.772）を、ダミーのオーバーライドの float のパラメータで再現した配置で、パネルの値（Influence、各 Volume の値と override、Result）を期待値と 1e-5 以内で比べる。`VolumeDebugPanelViewModelTests`: 同じ値が ViewModel の表に入る | `Build/test-log.txt` の doctest と xUnit の結果 |
| （規約）全体 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）、テスト用ダミーオーバーライド（FR-VOL-03。表に出すコンポーネント）
- Rendering Debugger の登録の仕組み（FR-DBG-01）
- エディタとランタイムのプロセス分離（FR-EDT-01）、編集結果とランタイム応答のやり取り（FR-EDT-03）

### 確認したいこと（決まるまで作業の計画に書かない）

1. Camera の候補と、Scene View のカメラの扱い。Scene View のカメラは ECS のカメラではなく、Volume Mask を持たない。おすすめ: 候補は ECS のカメラ（Tag が MainCamera のものを先頭）と「Scene View」にし、Scene View のカメラの Volume Mask は全 Layer とする。
2. Default の列の値。Default Profile があるとき、パラメータの既定値と Default Profile の値のどちらを出すか。おすすめ: ブレンドの手順 1 のあとの値（既定値を Default Profile で上書きしたもの）を出す。
3. 上の表に出す Volume の範囲。おすすめ: S-08 と同じく、Volume Mask を通り、t > 0 のもの（影響しているもの）だけを適用順に出す。
4. 比べる値の精度。おすすめ: テストは `DebugValues` の数値で比べ（1e-5）、画面の表示は S-08 と同じく小数 3 桁に丸める。
