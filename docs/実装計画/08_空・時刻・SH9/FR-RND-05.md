# FR-RND-05 大気散乱の空と環境光

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、D-RND-03、D-RND-06、D-RND-10、Q-TOD-03）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、D-TOD-04、D-ENG-52、D-TST-09、D-ENG-59、D-TST-12、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. `test_sky` で太陽高度を直接与える 3 パターンの画像テスト。`test_sky` は、新しいテストシーンとして [40_検証](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）（3 つの太陽高度の初めの案は 60°、15°、2°）。時刻を与える 4 パターンの画像テスト（`test_time_of_day`。FR-TOD-03）とは別のテストで、両方残す（空は時刻の仕組みより先に作る）。
2. SH9 の各係数が CPU 参照実装と絶対誤差 ≤ 1e-4。
3. Box Projection は、レイと箱の交点を CPU で解いた値と ≤ 1e-5（解析解なので値を絞れる）。
4. 空の輝度は、暫定値（案）「大気散乱を CPU 参照実装で同じ式で解いた値と、方向 16 点で相対誤差 ≤ 2%」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。LUT の解像度で誤差が決まる）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/PhysicallyBasedSky.h/.cpp` | `SDEngine::RenderPipeline::PhysicallyBasedSky` | Physically Based Sky オーバーライド（VolumeComponent。Add Override のカテゴリは Sky。D-VOL-10）。項目は HDRP の Physically Based Sky のうち Hillaire 2020 の LUT が使うもの（惑星の半径、Rayleigh / Mie / Ozone の係数と高さ、地面の色など）だけ。名前と既定値は HDRP のドキュメントのとおりにし、出典の URL を付ける（D-CNV-06） |
| RenderPipeline | `RenderPipeline/Sky/AtmosphereLutPasses.h/.cpp` | `AddTransmittanceLutPass`、`AddMultiScatteringLutPass`、`AddSkyViewLutPass` | Hillaire 2020 の 3 つの LUT を作るコンピュートのパス（D-RND-06）。解像度は論文の値（Transmittance 256×64、Multi-scattering 32×32、Sky-View 192×108）から始める。空の LUT は毎フレーム更新する（Q-TOD-03） |
| RenderPipeline | `RenderPipeline/Sky/SkyPass.h/.cpp` | `AddSkyPass` | パス 11（Sky / Atmosphere。D-RND-01）。Sky-View LUT から Scene Color の背景を描く |
| RenderPipeline | `RenderPipeline/Sky/EnvironmentCube.h/.cpp` | `SDEngine::RenderPipeline::EnvironmentCube` | 太陽が動いたときだけ環境キューブを作り直し、鏡面プリフィルタと SH9 を作る（D-RND-06）。面を数フレームに分ける更新は FR-TOD-03 で足す |
| RenderPipeline | `RenderPipeline/Lighting/DfgLutPass.h/.cpp` | `AddDfgLutPass` | Split-sum の DFG LUT（D-RND-03）。マルチスキャッタリング補償にも使う |
| RenderPipeline | `RenderPipeline/Lighting/ReflectionProbeData.h` | `SDEngine::RenderPipeline::ReflectionProbeData` | Runtime.exe が ECS から取り出して渡す Reflection Probe の描画用データ（箱、キューブ）。RenderPipeline は Scene を参照しない |
| RenderPipeline | `RenderPipeline/Lighting/ReflectionProbeCapture.h/.cpp` | `SDEngine::RenderPipeline::ReflectionProbeCapture` | ベイクの仕組みは作らず、Reflection Probe を置いたとき、動かしたとき、環境キューブを作り直したときに、実行時にキャプチャする |
| RenderPipeline（変更） | Deferred Lighting の IBL | — | IBL のスタブ（FR-RND-01）を、プリフィルタ済みキューブ ＋ DFG LUT（鏡面）、SH9（拡散）、Reflection Probe の Box Projection に替える。倍率は Environment Intensity（SH9）と Reflection Intensity（鏡面と Reflection Probe）で、この要件では既定の 1（D-RND-10。値を変える画面は FR-LGT-01） |
| RenderPipeline（変更） | MToon の GI Equalization | — | 定数の環境光の代用（D-TOON-09）を SH9 に替える（[12_描画](../../仕様書/描画/12_描画.md) §3.2） |
| Scene | `Scene/Components/ReflectionProbe.h/.cpp` | `SDEngine::Scene::ReflectionProbe` | Reflection Probe コンポーネント。項目は Unity の Reflection Probe と同じ名前で、Box Projection に要るもの（Box Size、Box Offset、Box Projection）だけ。型情報を登録する（FR-ECS-05、FR-ECS-07） |
| Scene | `Scene/Lighting/SunLight.h/.cpp` | `ResolveSunLight` | 太陽にするライトを決める。この要件では、シーンで最も明るい Directional Light（Lighting の Sun Source が空のときの規則。D-TOD-04）。Sun Source の参照は FR-LGT-01 で足す |
| Runtime.exe（変更） | `RenderExtractSystem`（FR-ECS-04） | — | Reflection Probe と、`ResolveSunLight` で決めた太陽（Directional Light）を RenderPipeline に渡す |
| シェーダ | `Runtime/Shaders/Sky/`: `AtmosphereCommon.hlsli`、`TransmittanceLut.hlsl`、`MultiScatteringLut.hlsl`、`SkyViewLut.hlsl`、`Sky.hlsl` | — | 大気散乱の式。CPU 参照実装と同じ式にする（置き場所は D-ENG-52） |
| シェーダ | `Runtime/Shaders/Lighting/`: `PrefilterSpecular.hlsl`、`ProjectSh9.hlsl`、`DfgLut.hlsl`、`BoxProjection.hlsli` | — | 鏡面プリフィルタ、SH9 の射影、DFG LUT、Box Projection |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AtmosphereReference.h/.cpp` | `IntegrateSkyRadianceReference`、`ProjectSh9Reference` | 大気散乱と SH9 の CPU 参照実装（テストの期待値。ランタイムには入れない） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/Sh9Tests.cpp`、`BoxProjectionTests.cpp`、`SkyRadianceTests.cpp` | — | 受け入れ条件 2〜4（GPU で求めて読み戻す doctest の GPU のテスト。D-TST-11） |
| Tests | `Tests/Runtime.Tests/Scene/SunLightTests.cpp` | — | 最も明るい Directional Light が選ばれる（CPU） |
| テストシーン | `Tests/Scenes/test_sky_60.scene`、`test_sky_15.scene`、`test_sky_2.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。水平な地面の平面、地平線と天頂が入るカメラ、Directional Light、Global Volume（Physically Based Sky と固定露出）。太陽高度 60°、15°、2° をシーンファイルを分けて与える（ヘッドレス実行の CLI を広げない） |

- Volume の置き場所は D-ENG-52 の (2)（`VolumeParameter` などは RenderPipeline、`Volume` コンポーネントは Scene）。
- 環境キューブの解像度も、論文の値の LUT と合わせて測った誤差を記録して決める（受け入れ条件 4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `test_sky` 3 パターンの画像テスト | ヘッドレス実行（FR-TST-01）で 3 つのシーンを `--compare <候補>`（D-EDT-16）で描き、候補（`Tests/Images/<シーン名>.png`）と比べる（承認前は候補。U-03-4） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. SH9 ≤ 1e-4 | `Sh9Tests`: GPU で射影した係数を読み戻し、CPU 参照実装と係数ごとに比べる | `Build/test-log.txt` の doctest の結果 |
| 3. Box Projection ≤ 1e-5 | `BoxProjectionTests`: GPU で求めた交点を読み戻し、CPU で解いた値と比べる | 同上 |
| 4. 空の輝度（暫定 16 方向 ≤ 2%） | `SkyRadianceTests`: 16 方向の輝度を CPU 参照実装と比べ、測った値と LUT の解像度をログに出す | `Build/test-log.txt` の測定値。[実装で確定すること](../../仕様書/実装で確定すること.md) への記録 |
| （関連）太陽にするライト | `SunLightTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）ホワイトファーネス | 「Deferred 描画の骨格」（FR-RND-01）の `test_furnace` を、DFG LUT とマルチスキャッタリング補償がそろった状態で判定し直す（[12_描画](../../仕様書/描画/12_描画.md) の FR-RND-01） | `Build/test-results.txt` |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (2)（切れない）: IBL のスタブ（FR-RND-01）を本物の IBL と DFG LUT に、トゥーンの定数の環境光（FR-TOON-02）を SH9 に替えるので、06 の `test_furnace`、`test_clustered_lights`、`test_shadows` と、07 の `test_toon`、`test_skinning_pose`、`test_animation_pose`（ほかに環境光を受ける前のテストシーンがあれば同じ）の候補は、未承認（`approved: false`）のものに限って作り直してよい。作り直したら、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く。承認済みの golden は書き換えない | 変更履歴の行、`Tests/Images/manifest.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、固定露出と暫定トーンマップ（FR-RND-02）、影（CSM・シャドウアトラス）（FR-RND-04）
- Volume のコア（FR-VOL-01）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）
- MToon のシェーディング（FR-TOON-02。GI Equalization を SH9 に替えるため）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `test_sky` の中身: 水平な地面の平面、地平線と天頂が入るカメラ、Directional Light、Global Volume（Physically Based Sky と固定露出）。太陽高度 60°、15°、2° の 3 パターンは、シーンファイルを分けて与える。40_検証 §3.8 に書く（仕様書の変更）。
- Physically Based Sky の項目は、HDRP の項目のうち Hillaire 2020 の LUT が使うものだけ。名前と既定値は HDRP のドキュメントのとおりで、出典の URL を付ける（D-CNV-06）。
- Reflection Probe はベイクせず、置いたとき、動かしたとき、環境キューブを作り直したときに実行時にキャプチャする。項目は Unity と同じ名前で Box Size、Box Offset、Box Projection だけ。
- 3 つの LUT の解像度は Hillaire 2020 の論文の値から始め、測った誤差を記録する。
