# FR-LGT-01 Lighting ウィンドウの Environment

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§3.4、S-13）、[csharp-editor](../../rules/csharp-editor.md)、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. UI 自動化（FlaUI）: S-13 の Environment の要素（Sky、Sun Source、Environment Intensity、Reflection Intensity）の存在、並び、名前（画素は判定しない）。
2. ViewModel テスト: 値を変えて保存し、読み込み直して一致する。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Lighting/LightingWindowViewModel.cs` | `LightingWindowViewModel` | Lighting ウィンドウ全体。ここでは Environment の節だけを持つ。Realtime GI と Active Override は FR-LGT-02、03 で足す |
| Editor.Core | `Editor.Core/Lighting/EnvironmentSettingsViewModel.cs` | `EnvironmentSettingsViewModel` | Sky（Physically Based Sky だけ）、Sun Source（Directional Light の参照）、Environment Intensity、Reflection Intensity。変更は Undo のコマンドで行い（D-EDT-10）、ランタイムに送る |
| Editor.Core | `Editor.Core/Lighting/EnvironmentSettings.cs` | `EnvironmentSettings` | 保存するデータ（置き場所は確認したいこと 1） |
| Editor | `Editor/Lighting/LightingWindow.xaml(.cs)` | `LightingWindow` | S-13 の Environment の節。属性で自己登録するパネル（D-EDT-09）。Window メニューから開く |
| RenderPipeline | `RenderPipeline/Lighting/EnvironmentLightingSettings.h` | `SDEngine::RenderPipeline::EnvironmentLightingSettings` | 太陽にするライト、Environment Intensity、Reflection Intensity。空と環境光（FR-RND-05）がこれを使う（意味は確認したいこと 2） |
| Runtime.exe | エディタとの通信の受け口 | — | 受け取った Environment の値を RenderPipeline に渡す（メッセージの形は [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) に合わせる） |
| Tests | `Tests/Editor.Tests/Lighting/EnvironmentSettingsViewModelTests.cs` | — | 受け入れ条件 2 |
| Tests | `Tests/Editor.UiTests/Lighting/LightingWindowEnvironmentTests.cs` | — | 受け入れ条件 1（FlaUI。L2） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. S-13 の Environment の要素の存在、並び、名前 | FlaUI で Editor.exe を起動して Lighting ウィンドウを開き、4 つの要素の名前と並びを S-13 と比べる（画素は見ない） | `Build/test-results.txt` の UI 自動化の行 |
| 2. 値を変えて保存し、読み込み直して一致 | `EnvironmentSettingsViewModelTests`: 4 つの値を変え、保存 → 読み込みで完全一致（D-TST-04 のシリアライズの往復） | `Build/test-log.txt` の xUnit の結果 |
| （関連）値が描画に効く | Environment Intensity と Reflection Intensity を変えたとき、空と環境光の出力が変わることを手で確かめ、スクリーンショットを残す（合否には入れない） | スクリーンショット |

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）
- ドッキングとレイアウトの復元（FR-EDT-04）、メニュー・ツールバー・ステータスバー（FR-EDT-05）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）、全編集操作の Undo / Redo（FR-EDT-08）、シーンの保存と読み込み（FR-EDT-09）
- 型情報からの自動表示（FR-INS-03。Sun Source の参照の欄を使い回す）
- C# の単体テスト（FR-TST-03）。UI 自動化（FlaUI。`Tests/Editor.UiTests/`）の土台

### 確認したいこと（決まるまで作業の計画に書かない）

1. **Environment の値の置き場所。** 仕様書は「保存し、読み込み直して」とだけ書く。おすすめ: シーンの JSON に持つ（Unity の Lighting の Environment もシーンごと）。
2. **Environment Intensity と Reflection Intensity の意味。** [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §5 は「意味は 12_描画 が持つ」と書くが、[12_描画](../../仕様書/描画/12_描画.md) に記述が無い。おすすめ: Unity と同じく、Environment Intensity は環境光（SH9 の拡散）の倍率、Reflection Intensity は鏡面の IBL（プリフィルタ済みキューブと Reflection Probe）の倍率。既定値は 1（S-13）、範囲も Unity と同じ。決めたら 12_描画 に書く。
3. **Lighting の Sun Source と、Time Of Day の Sun Source の関係。** 両方に Sun Source がある（S-13、S-16）。おすすめ: 空と環境光は Lighting の Sun Source の向きを使い、Time Of Day は自分の Sun Source の向きを回す。2 つが別のライトを指すときは Console に警告を 1 回出す。
4. **Sun Source が空のときの扱い。** おすすめ: Unity と同じく、シーンで最も明るい Directional Light を使う。
