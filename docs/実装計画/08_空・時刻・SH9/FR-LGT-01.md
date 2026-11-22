# FR-LGT-01 Lighting ウィンドウの Environment

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§3.4、S-13）、[12_描画](../../仕様書/描画/12_描画.md) の環境光の倍率の表（D-RND-10）、D-TOD-04、D-ENG-59、D-ENG-61、D-ENG-62、[csharp-editor](../../rules/csharp-editor.md)、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. UI 自動化（FlaUI）: S-13 の Environment の要素（Sky、Sun Source、Environment Intensity、Reflection Intensity）の存在、並び、名前（画素は判定しない）。
2. ViewModel テスト: 値を変えて保存し、読み込み直して一致する。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Lighting/LightingWindowViewModel.cs` | `LightingWindowViewModel` | Lighting ウィンドウ全体。ここでは Environment の節だけを持つ。Realtime GI と Active Override は FR-LGT-02、03 で足す |
| Editor.Core | `Editor.Core/Lighting/EnvironmentSettingsViewModel.cs` | `EnvironmentSettingsViewModel` | Sky（Physically Based Sky だけ）、Sun Source（Directional Light の参照）、Environment Intensity、Reflection Intensity（既定はどちらも 1。範囲は Unity と同じ。D-RND-10）。変更は Undo のコマンドで行い（D-EDT-10）、ランタイムに送る |
| Editor.Core | `Editor.Core/Lighting/EnvironmentSettings.cs` | `EnvironmentSettings` | 保存するデータ。シーンのファイル（D-ENG-59 の YAML。FR-ECS-06）の RenderSettings（クラス ID 104）のドキュメントに持つ（Unity と同じ。D-ENG-61 (6)）。RenderSettings は `--- !u!104 &2` で、GameObject より前に置く（D-ENG-62 (3)）。項目名は Unity の RenderSettings に合わせる: Sun Source は `m_Sun`、Environment Intensity は `m_AmbientIntensity`、Reflection Intensity は `m_ReflectionIntensity`（型情報の名前は `sun`、`ambientIntensity`、`reflectionIntensity`。D-ENG-61 (7)、D-ENG-62 (2)。作るときに Unity のファイルで確かめる）。Sky の種類は Physically Based Sky だけなので書かない |
| Editor | `Editor/Lighting/LightingWindow.xaml(.cs)` | `LightingWindow` | S-13 の Environment の節。属性で自己登録するパネル（D-EDT-09）。Window メニューから開く |
| RenderPipeline | `RenderPipeline/Lighting/EnvironmentLightingSettings.h` | `SDEngine::RenderPipeline::EnvironmentLightingSettings` | 太陽にするライト、Environment Intensity（SH9 の拡散の倍率）、Reflection Intensity（鏡面の IBL と Reflection Probe の倍率）（D-RND-10）。空と環境光（FR-RND-05）がこれを使う |
| EditorLink | エディタとの通信の受け口（D-ENG-52） | — | 受け取った Environment の値を Runtime.exe に渡す。シーンの設定なので、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §3.4 のシーンのデータの同期（全体送り直しと編集）に載せる |
| Scene（変更） | `Scene/Lighting/SunLight.h/.cpp` | `ResolveSunLight` | 太陽にするライトを決める。Sun Source のライトを使い、空のときはシーンで最も明るい Directional Light を使う（D-TOD-04。空のときの規則は FR-RND-05 で作ったもの） |
| Runtime.exe（変更） | `RenderExtractSystem`（FR-ECS-04） | — | `ResolveSunLight` で決めたライトと Environment の値を RenderPipeline に渡す |
| Tests | `Tests/Editor.Tests/Lighting/EnvironmentSettingsViewModelTests.cs` | — | 受け入れ条件 2 |
| Tests | `Tests/Editor.UiTests/Lighting/LightingWindowEnvironmentTests.cs` | — | 受け入れ条件 1（FlaUI。D-ENG-56。L2） |
| Tests | `Tests/Runtime.Tests/Scene/SunLightTests.cpp`（変更） | — | Sun Source を指したときはそのライト、空のときは最も明るい Directional Light が選ばれる（CPU） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. S-13 の Environment の要素の存在、並び、名前 | FlaUI で Editor.exe を `--test-scene <シーンのファイル>`（D-EDT-16）で起動して Lighting ウィンドウを開き、4 つの要素の名前と並びを S-13 と比べる（画素は見ない） | `Build/test-results.txt` の UI 自動化の行 |
| 2. 値を変えて保存し、読み込み直して一致 | `EnvironmentSettingsViewModelTests`: 4 つの値を変え、シーンの保存 → 読み込みで完全一致（D-TST-04 のシリアライズの往復） | `Build/test-log.txt` の xUnit の結果 |
| （関連）太陽にするライトの選び方 | `SunLightTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）値が描画に効く | Environment Intensity と Reflection Intensity を変えたとき、空と環境光の出力が変わることを手で確かめ、スクリーンショットを残す（合否には入れない） | スクリーンショット |

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）
- ドッキングとレイアウトの復元（FR-EDT-04）、メニュー・ツールバー・ステータスバー（FR-EDT-05）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）、全編集操作の Undo / Redo（FR-EDT-08）、シーンの保存と読み込み（FR-EDT-09）
- 型情報からの自動表示（FR-INS-03。Sun Source の参照の欄を使い回す）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- C# の単体テスト（FR-TST-03）。UI 自動化（FlaUI。`Tests/Editor.UiTests/`）の土台

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Environment の値は、シーンのファイルにシーンごとの設定として持つ（Unity と同じ）。置き場所は RenderSettings（クラス ID 104）のドキュメント（D-ENG-61 (6)）。

### 決めたこと（2026-11-22。D-ENG-62）

- RenderSettings は `--- !u!104 &2` で GameObject より前に置く。項目名は Unity の RenderSettings に合わせる（`m_Sun`、`m_AmbientIntensity`、`m_ReflectionIntensity`）。Sky の種類は書かない。利用者の回答（2026-11-22）:「全部おすすめでいいよ」。
- Environment Intensity は SH9 の拡散の倍率、Reflection Intensity は鏡面の IBL と Reflection Probe の倍率。既定はどちらも 1、範囲は Unity と同じ（D-RND-10。12_描画 に書いてある）。
- 空と環境光は Lighting の Sun Source のライトを使い、Time Of Day は自分の Sun Source を回す。2 つが別のライトを指すときの警告は FR-TOD-03 で作る（D-TOD-04）。
- Sun Source が空のときは、シーンで最も明るい Directional Light を使う（D-TOD-04）。
