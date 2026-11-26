# FR-LGT-01 Lighting ウィンドウの Environment

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[30_LightingとGameView](../../仕様書/エディタ/30_LightingとGameView.md) §2、§3.4、S-13）、[12_描画](../../仕様書/描画/12_描画.md) の環境光の倍率の表（D-RND-10）、[02_規約](../../仕様書/基盤/02_規約.md) §3.4 の RenderSettings の行、決定記録（D-TOD-04、D-ENG-59、D-ENG-61、D-ENG-62、D-ENG-56、D-EDT-16）、[csharp-editor](../../rules/csharp-editor.md)、[coding-style](../../rules/coding-style.md) から作った。名前は 03 の作業の計画（`SetFieldsCommand`、`EditorApp.Launch`、`InspectorViewModelBuilder`、`RenderExtractSystem`）と、このまとまりの「大気散乱の空と環境光」（FR-RND-05）に合わせた。

### 受け入れ条件（仕様書のまま）

1. UI 自動化（FlaUI）: S-13 の Environment の要素（Sky、Sun Source、Environment Intensity、Reflection Intensity）の存在、並び、名前（画素は判定しない）。
2. ViewModel テスト: 値を変えて保存し、読み込み直して一致する。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Editor.Core/Lighting/EnvironmentSettings.cs` | `EnvironmentSettings` | 保存するデータ（record）。`Sun`（エンティティ参照。無参照は `{fileID: 0}`。D-ENG-62 (4)）、`AmbientIntensity`（既定 1）、`ReflectionIntensity`（既定 1）。シーンのファイル（D-ENG-59 の YAML。FR-ECS-06）の RenderSettings（`--- !u!104 &2`。GameObject より前。D-ENG-62 (3)）に `m_Sun`、`m_AmbientIntensity`、`m_ReflectionIntensity` で書く（D-ENG-61 (6)、D-ENG-62 (2)）。Sky の種類は Physically Based Sky だけなので書かない |
| Editor.Core | シーンの読み書き（FR-EDT-09、FR-ECS-06。変更） | — | シーンのデータに `EnvironmentSettings` を持たせ、RenderSettings のドキュメントを読み書きする。RenderSettings の無い古いシーンは既定値で読む |
| Editor.Core | `Editor.Core/Lighting/LightingWindowViewModel.cs` | `LightingWindowViewModel` | Lighting ウィンドウ全体。ここでは Environment の節（`Environment` プロパティ）だけを持つ。Realtime GI と Active Override は「Realtime GI の状態パネル」（FR-LGT-02）と「Active Override の表示」（FR-LGT-03）で足す |
| Editor.Core | `Editor.Core/Lighting/EnvironmentSettingsViewModel.cs` | `EnvironmentSettingsViewModel` | Sky（選択肢は Physically Based Sky の 1 つだけ）、Sun Source（Directional Light の参照の欄。FR-INS-03 の参照の欄を使い回し、Light の Type が Directional のエンティティだけを受ける）、Environment Intensity、Reflection Intensity（スライダーと数値。範囲は Unity と同じ。D-RND-10）。変更は Undo のコマンドで行い（D-EDT-10）、ランタイムに送る |
| Editor.Core | `Editor.Core/Undo/SetEnvironmentSettingsCommand.cs` | `SetEnvironmentSettingsCommand` | `EnvironmentSettings` の前後の値を持つ Undo のコマンド（`IUndoableCommand`）。スライダーを動かしている間の変更は 1 つにまとめる（03 の `UndoTransaction` と同じ扱い） |
| Editor | `Editor/Lighting/LightingWindow.xaml(.cs)` | `LightingWindow` | S-13 の Environment の節。属性で自己登録するパネル（D-EDT-09）。Window メニューから開く（置き場所は「実装で確かめること」）。AutomationId は `Lighting.Environment.Sky`、`.SunSource`、`.EnvironmentIntensity`、`.ReflectionIntensity` |
| Editor.Core | 通信（D-ENG-52 の (4)。`Protocol/protocol.json` に足す） | Environment の変更（`DocPatch`。決めたこと 1） | 受け取ったランタイムが、シーンの RenderSettings の値を書き換える。シーン全体の送り直し（21 §3.4）では、シーンの YAML に入っている RenderSettings（`--- !u!104 &2`）をそのまま読む。新しいメッセージは足さない（決めたこと 1） |
| RenderPipeline | `RenderPipeline/Lighting/EnvironmentLightingSettings.h` | `SDEngine::RenderPipeline::EnvironmentLightingSettings` | Environment Intensity（SH9 の拡散の倍率）、Reflection Intensity（鏡面の IBL と Reflection Probe の倍率）（D-RND-10）。FR-RND-05 の `EnvironmentLighting` がこれを持ち、Deferred Lighting と MToon の GI Equalization に掛ける |
| Scene | `Scene/RenderSettings.h/.cpp` | `SDEngine::Scene::RenderSettings` | ランタイムのシーンが持つ RenderSettings（`sun`、`ambient_intensity`、`reflection_intensity`）。シーンの YAML の読み込み（`LoadSceneYaml`）と書き出し（`WriteSceneYaml`）で、C# と同じバイト列にする（D-ENG-62 (5)） |
| EditorLink | `Runtime/EditorLink/SceneCommandApplier.cpp`（変更） | — | Environment の変更のメッセージを受け、`Scene::RenderSettings` を書き換える |
| Scene（変更） | `Scene/Lighting/SunLight.h/.cpp` | `ResolveSunLight` | Sun Source のライト（`RenderSettings::sun`）が Directional Light ならそれを使い、空のときはシーンで最も明るい Directional Light を使う（D-TOD-04。空のときの規則は FR-RND-05 で作ったもの） |
| Runtime.exe（変更） | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | — | `ResolveSunLight` で決めたライトと、`RenderSettings` の 2 つの倍率を `RenderScene` に詰める |
| Tests | `Tests/Editor.Tests/Lighting/EnvironmentSettingsViewModelTests.cs` | — | 受け入れ条件 2 |
| Tests | `Tests/Editor.UiTests/Lighting/LightingWindowEnvironmentTests.cs` | — | 受け入れ条件 1（FlaUI。D-ENG-56。L2） |
| Tests | `Tests/Runtime.Tests/Scene/SunLightTests.cpp`（変更） | — | Sun Source を指したときはそのライト、空のときは最も明るい Directional Light が選ばれる（CPU） |
| Tests | `Tests/Runtime.Tests/Scene/RenderSettingsYamlTests.cpp` | — | C++ の書き出しと C# の書き出しが同じバイト列になる（D-ENG-62 (5)。比べる YAML は C# のテストが書いたファイル） |
| テストシーン | `Tests/Scenes/lighting_environment.scene` | — | Directional Light を 2 つ（名前を変える）と Camera。RenderSettings の Sun Source は 1 つ目を指す（D-TST-09） |

### 手順

0. 前の要件の形を確かめる: シーンのファイルの読み書き（FR-EDT-09、FR-ECS-06）が RenderSettings のドキュメントを読み飛ばしているか、エラーにしているか。参照の欄（FR-INS-03）を、Inspector の外（Lighting ウィンドウ）で使えるか。
1. `EnvironmentSettings` と、シーンのファイルの RenderSettings の読み書きを作る。テストを先に書く（下の 1）。Unity のシーンのファイルを 1 つ読み、RenderSettings の項目名（`m_Sun`、`m_AmbientIntensity`、`m_ReflectionIntensity`）を確かめる（D-ENG-62 (2)。読むファイルと、確かめられないときの扱いは決めたこと 3）。
2. `EnvironmentSettingsViewModel`、`LightingWindowViewModel`、`SetEnvironmentSettingsCommand` を作る。テストを先に書く（下の 2）。
3. `LightingWindow` を既存のドッキング可能なパネルとして登録し、`Window > Rendering > Lighting` から開けるようにする。既定レイアウトにない初回はフロート表示する（FR-EDT-11）。閉じたパネルは再表示し、すでに開いている場合は同じパネルを選択して前面に出す。タブのドッキング、切り離し、レイアウトの保存と復元は既存の共通機構を使う。UI 自動化のテストを書く（下の 3）。
4. `Scene::RenderSettings`、通信のメッセージ、`SceneCommandApplier` の受け口を作る。C++ の YAML の往復のテスト（`RenderSettingsYamlTests`）を通す。
5. `ResolveSunLight` を Sun Source を見る形に広げる。テストを先に書く（下の 4）。
6. `RenderExtractSystem` と FR-RND-05 の `EnvironmentLighting` に 2 つの倍率をつなぐ。

### テストコード

```csharp
// Tests/Editor.Tests/Lighting/EnvironmentSettingsViewModelTests.cs（受け入れ条件 2）
[Fact]
public void ChangedEnvironmentValuesSurviveSaveAndReload()
{
    var scene = TestScenes.Load("Tests/Scenes/lighting_environment.scene");
    var undo = new UndoStack();
    var viewModel = new EnvironmentSettingsViewModel(scene, undo, new RecordingRuntimeSender());

    viewModel.SunSource = scene.FindEntity("Sun B");
    viewModel.EnvironmentIntensity = 0.25f;
    viewModel.ReflectionIntensity = 0.75f;

    var path = TempFiles.Create(".scene");
    SceneFile.Save(scene, path);
    var reloaded = SceneFile.Load(path);

    Assert.Equal(scene.Environment, reloaded.Environment);   // record の値の比較（完全一致。D-TST-04）
    Assert.Equal(File.ReadAllBytes(path), SceneFile.Serialize(reloaded));
}

[Fact]
public void DefaultsAreOneAndSunIsEmpty()
{
    var settings = new EnvironmentSettings();
    Assert.Null(settings.Sun);
    Assert.Equal(1.0f, settings.AmbientIntensity);
    Assert.Equal(1.0f, settings.ReflectionIntensity);
}

[Fact]
public void ChangingIntensityIsUndoable()
{
    // 値を変え、Undo で戻り、Redo で戻る。ランタイムへの送信は変更ごとに 1 回
}
```

```csharp
// Tests/Editor.UiTests/Lighting/LightingWindowEnvironmentTests.cs（受け入れ条件 1）
[Fact]
public void EnvironmentSectionShowsFourElementsInOrder()
{
    using var app = EditorApp.Launch(testScene: "Tests/Scenes/lighting_environment.scene");
    var window = app.OpenWindow("Rendering", "Lighting");
    var ids = new[] { "Sky", "SunSource", "EnvironmentIntensity", "ReflectionIntensity" }
        .Select(name => $"Lighting.Environment.{name}").ToArray();
    var elements = ids.Select(id => window.FindFirstDescendant(cf => cf.ByAutomationId(id))).ToArray();
    Assert.All(elements, Assert.NotNull);
    Assert.Equal(new[] { "Sky", "Sun Source", "Environment Intensity", "Reflection Intensity" },
                 elements.Select(LabelOf));
    Assert.True(elements.Select(e => e.BoundingRectangle.Top).SequenceEqual(
                elements.Select(e => e.BoundingRectangle.Top).Order()));   // 上から並ぶ
}
```

```cpp
// Tests/Runtime.Tests/Scene/SunLightTests.cpp（足す）
TEST_CASE("ResolveSunLight uses the sun source when it is a directional light")
{
    SDEngine::Scene::Scene scene;
    const auto bright = AddLight(scene, LightType::Directional, 3.0f);
    const auto chosen = AddLight(scene, LightType::Directional, 1.0f);
    scene.GetRenderSettings().sun = chosen;
    CHECK(SDEngine::Scene::ResolveSunLight(scene) == chosen);
    scene.GetRenderSettings().sun = {};
    CHECK(SDEngine::Scene::ResolveSunLight(scene) == bright);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 名前（`TestScenes.Load`、`SceneFile`、`app.OpenWindow` など）は、03 で作ったテストの道具の名前に合わせる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. S-13 の Environment の要素の存在、並び、名前 | `LightingWindowEnvironmentTests`: FlaUI で Editor.exe を `--test-scene Tests/Scenes/lighting_environment.scene`（D-EDT-16）で起動して Lighting ウィンドウを開き、4 つの要素の AutomationId、ラベル、上からの並びを S-13 と比べる（画素は見ない） | `Build/test-results.txt` の UI 自動化の行 |
| （関連）Lighting パネルの開閉とレイアウト | `Window > Rendering > Lighting` から開き、初回はフロート表示されること、再度選んでも重複せず選択されること、閉じてから再表示できることを確かめる。ドッキングして保存・再起動し、位置が復元されることを確認する | UI 自動化とレイアウト復元のテスト結果 |
| 2. 値を変えて保存し、読み込み直して一致 | `EnvironmentSettingsViewModelTests`: 3 つの値を変え、シーンの保存 → 読み込みで完全一致（D-TST-04 のシリアライズの往復）。Sky は選択肢が 1 つなので値を変えない | `Build/test-log.txt` の xUnit の結果 |
| （関連）C++ と C# の YAML の一致 | `RenderSettingsYamlTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）太陽にするライトの選び方 | `SunLightTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）値が描画に効く | Environment Intensity と Reflection Intensity を 0 と 1 にしたとき、空と環境光の出力が変わることを手で確かめ、スクリーンショットを残す（合否には入れない） | スクリーンショット |
| （規約）自分のコードの警告 0（C++ と C#） | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）
- ドッキングとレイアウトの復元（FR-EDT-04）、メニュー・ツールバー・ステータスバー（FR-EDT-05）、パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11）、全編集操作の Undo / Redo（FR-EDT-08）、シーンの保存と読み込み（FR-EDT-09）
- 型情報からの自動表示（FR-INS-03。Sun Source の参照の欄を使い回す）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- C# の単体テスト（FR-TST-03）。UI 自動化（FlaUI。`Tests/Editor.UiTests/`）の土台

### 実装で確かめること

- Unity の RenderSettings の項目名と、Environment Intensity（Unity の Intensity Multiplier）と Reflection Intensity の範囲を、Unity のファイルとドキュメントで確かめる（D-ENG-62 (2)、D-RND-10。手順は決めたこと 3）。
- Sun Source の欄に Directional Light 以外の Light を落としたときの扱いを、参照の欄（FR-INS-03）の `requires` の仕組みでできるか確かめる。できなければ、後から変えやすい形で決めて（D-PH-31）、決めた内容と理由をコミットの本文に「自己解決: ...」の行で書く。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Environment の値は、シーンのファイルにシーンごとの設定として持つ（Unity と同じ）。置き場所は RenderSettings（クラス ID 104）のドキュメント（D-ENG-61 (6)）。

### 決めたこと（2026-11-22。D-ENG-62）

- RenderSettings は `--- !u!104 &2` で GameObject より前に置く。項目名は Unity の RenderSettings に合わせる（`m_Sun`、`m_AmbientIntensity`、`m_ReflectionIntensity`）。Sky の種類は書かない。利用者の回答（2026-11-22）:「全部おすすめでいいよ」。
- Environment Intensity は SH9 の拡散の倍率、Reflection Intensity は鏡面の IBL と Reflection Probe の倍率。既定はどちらも 1、範囲は Unity と同じ（D-RND-10。12_描画 に書いてある）。
- 空と環境光は Lighting の Sun Source のライトを使い、Time Of Day は自分の Sun Source を回す。2 つが別のライトを指すときの警告は FR-TOD-03 で作る（D-TOD-04）。
- Sun Source が空のときは、シーンで最も明るい Directional Light を使う（D-TOD-04）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: RenderSettings の値は、シーンのドキュメントへの `DocPatch{guid, path, value}`（FR-INS-08 の決めたこと 3 と同じ命令）で送る。`guid` はシーンの GUID、`path` は RenderSettings の中の経路（例: `RenderSettings.m_AmbientIntensity`、`RenderSettings.m_Sun`）。1 回の編集で 3 つの値を変えるとき（Undo など）は `DocPatch` を続けて送る。全体送り直し（`SyncDoc` のシーンの YAML）には RenderSettings がそのまま入る（決めたこと（D-ENG-62）の `--- !u!104 &2`）。ランタイムは `path` の先頭が `RenderSettings` のものを、RenderSettings を持つ 1 つのリソースへ写す関数 1 つで受ける。理由: 新しいメッセージを足さずに済み、RenderSettings の項目を足すときも経路が増えるだけで済む。
2. 自己解決（D-PH-31）: Sun Source が指すライトが消されたときは、参照の値（エンティティの GUID）を消さずに残し、解決できないあいだは空として扱って、空のときの規則（最も明るい Directional Light。FR-RND-05 の決めたこと 5）で選ぶ。Inspector の欄は Unity と同じく「Missing」と出す（参照の欄（FR-INS-03）の解決できない参照の出し方）。Undo で消したライトが同じ GUID で戻ると、参照もそのまま解決する。理由: 消したときに参照を書き換える処理と、その Undo が要らず、ほかの参照の欄とも同じ扱いになる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

3. 「Unity のファイルで確かめる」の手順は、固定露出と暫定トーンマップ（FR-RND-02）の決めたこと 5 に従う（docs に書いてある名前と値を正とし、無いものはこの PC の Unity 6000.6.10f1 のインストール先のファイルを読んで確かめ、確かめられないときは docs の値で進めて報告に書く）。シーンのファイルは、URP の空のテンプレートの `SampleScene.unity` を読む。
