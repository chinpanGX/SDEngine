# SDEngine

DirectX 12 と C++23 のレンダラーと、Unity 風の WPF のシーンエディタからなるゲームエンジン。開発中。

機能、構成、動作環境は [SDEngine の概要](docs/概要.md) を参照する。ほかの文書は [docs/README.md](docs/README.md) から読む。

ゲーム制作を始める人は、[エディタ利用ガイド](docs/エディタ利用ガイド.md) を参照する。このガイドは、初回の準備、普段の起動、最初のシーンを保存するまでの操作をまとめている。

## ライセンス

ソースコードは、[MIT License](LICENSE)。ここでのソースコードは、`Runtime/`、`Editor/`、`Tests/`、`Tools/` のスクリプト、`docs/` のこと。

**これらのフォルダには、第三者が作ったものも入っている。MIT License は、次の表のものには適用しない。** 表のものは、それぞれのライセンスに従う。

| 場所 | 中身 | ライセンス |
|---|---|---|
| `Samples/Demo/Assets/` | 資材 | 下の「資材のクレジットとライセンス」の表 |
| `External/` | ライブラリ（submodule） | それぞれのライブラリのライセンス |
| `Runtime/Shaders/` のうち、第三者の資料から作ったシェーダー | `PbrNeutral.hlsli`（Khronos PBR Neutral）など | シェーダーごとに違う（Apache-2.0、BSD 3-Clause、MIT）。一覧は [Tools/ThirdPartyNotices.json](Tools/ThirdPartyNotices.json) の `assets` |
| `Runtime/Shaders/PostProcess/` の `ColorGrading.hlsli`、`ColorGradingLut.hlsl`、`Tonemapping.hlsli`、`Bloom.hlsl`、`Uber.hlsl`、`Final.hlsl`、`FinalCommon.hlsli`、`Sampling.hlsli`、`DepthOfFieldGaussian.hlsl`、`DepthOfFieldBokeh.hlsl`、`MotionBlur.hlsl`、`PaniniProjection.h`、`LensDistortion.hlsli`、`ScreenSpaceLensFlare.hlsl`。`Runtime/Shaders/` の `ClusteredLighting.hlsli`、`ShadowCaster.hlsl`。`Runtime/RenderPipeline/` の `PostProcess/ColorGradingParameters.h`、`PostProcess/ColorGradingParameters.cpp`、`PostProcess/PostProcessEffects.h`、`PostProcess/PostProcessEffects.cpp`、`PostProcess/DepthOfFieldPasses.cpp`、`PostProcess/BloomPass.cpp`、`PunctualLights.h`、`PunctualLights.cpp`、`Shadows/ShadowConstants.h`、`Volume/VolumeManager.h`、`Volume/VolumeManager.cpp`。`Runtime/Scene/UI/` の `GridLayoutMath`、`LayoutGroupMath`、`ScrollMath`（どれも `.h` と `.cpp`）。`Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.cpp` | URP か uGUI を出典にした実装と、出典を確かめている実装。書き直し中 | MIT の対象外として扱う（URP と uGUI は Unity Companion License） |
| `Runtime/Resources/Fonts/NotoSansJP-Regular.ttf`、`Editor/Editor/Fonts/NotoSansJP-*.ttf` | フォント Noto Sans JP | [SIL Open Font License 1.1](Runtime/Resources/Fonts/NotoSansJP-OFL.txt) |
| `Editor/Editor/Fonts/MaterialSymbolsOutlined.ttf` | フォント Material Symbols Outlined | [Apache-2.0](Editor/Editor/Fonts/MaterialSymbols-LICENSE.txt) |
| `Tools/MarkdownViewer/assets/vendor/` | highlight.js、Mermaid、KaTeX（配布されたままのファイル） | highlight.js は [BSD 3-Clause](Tools/MarkdownViewer/assets/vendor/highlight/LICENSE)、Mermaid は [MIT](Tools/MarkdownViewer/assets/vendor/mermaid/LICENSE)（[含まれるもの](Tools/MarkdownViewer/assets/vendor/mermaid/THIRD_PARTY_NOTICES)）、KaTeX は [MIT](Tools/MarkdownViewer/assets/vendor/katex/LICENSE) |
| `Tools/ThirdPartyLicenses/` | 第三者のライセンスの原文 | それぞれの著作権者のもの |
| `Tools/AssetConvert/source/` | 歩行のモーションの元の BVH | [CC BY-NC 4.0](Tools/AssetConvert/source/LICENSE.txt)（非営利に限る） |
| `Tests/Data/KayKit/`、`Tests/Data/Placement/` | テスト用のモデル（KayKit Medieval Hexagon Pack） | [CC0](Tests/Data/KayKit/LICENSE) |
| `Tests/Data/Flip/expected.json` | NVIDIA FLIP のテストの期待値 | BSD 3-Clause |
| `Tests/Data/urp_reference.json` | Unity の URP の Volume オーバーライドの名前と、実行順を写したテスト用の値 | Unity Companion License |

ソースに取り入れた第三者のコード（シェーダーなど）の出典とライセンスは、[Tools/ThirdPartyNotices.json](Tools/ThirdPartyNotices.json) を見る。原文は `Tools/ThirdPartyLicenses/` にある。`Samples/Demo/Assets/` の外の資材（フォント、テストのデータ）の台帳は、[Samples/Demo/Assets/LICENSES.json](Samples/Demo/Assets/LICENSES.json)。

## 資材のクレジットとライセンス

`Samples/Demo/Assets/` の資材は、第三者が作ったもの。資材ごとにライセンスが違う。

**このリポジトリには、非営利に限る資材が入っている。その資材は、歩行のモーション（CC BY-NC 4.0）。** 収益化した動画や、有償の配布には使えない。

| 資材 | 場所 | 作者、著作権表示 | ライセンス | 入手元 | 変更 |
|---|---|---|---|---|---|
| キャラクター VRM1_Constraint_Twist_Sample | [Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample](Samples/Demo/Assets/Characters/VRM1_Constraint_Twist_Sample/LICENSE.md) | pixiv Inc.、(c) 2022 pixiv Inc. | [VRM Public License 1.0](https://vrm.dev/licenses/1.0/) | https://github.com/vrm-c/vrm-specification/tree/master/samples/VRM1_Constraint_Twist_Sample | なし |
| 歩行のモーション walk_normal_002.vrma | [Samples/Demo/Assets/Motions/Walk](Samples/Demo/Assets/Motions/Walk/NOTICE.md) | Bandai Namco Research Inc.、(c) 2022 Bandai Namco Research Inc. | [CC BY-NC 4.0](Samples/Demo/Assets/Motions/Walk/LICENSE.txt)（非営利に限る） | https://github.com/BandaiNamcoResearchInc/Bandai-Namco-Research-Motiondataset （`dataset-1_walk_normal_002.bvh`） | BVH から VRM Animation に変換。レストの姿勢を T ポーズに組み直し。joint_Root の移動を削除。単位をメートルに変更 |
| アイドルのモーション idle_loop.vrma | [Samples/Demo/Assets/Motions/Idle](Samples/Demo/Assets/Motions/Idle/NOTICE.md) | pixiv Inc.、Copyright (c) 2023 pixiv Inc. | [MIT](Samples/Demo/Assets/Motions/Idle/LICENSE.txt) | https://github.com/pixiv/ChatVRM （`public/idle_loop.vrma`） |
| 背景 KayKit Forest Nature Pack（無料版） | [Samples/Demo/Assets/Environment/KayKit/Forest](Samples/Demo/Assets/Environment/KayKit/Forest/License.txt) | Kay Lousberg（ https://www.kaylousberg.com ） | [CC0](Samples/Demo/Assets/Environment/KayKit/Forest/License.txt) | https://kaylousberg.itch.io/kaykit-forest | なし（glTF だけを置いた） |
| 背景 KayKit City Builder Bits | [Samples/Demo/Assets/Environment/KayKit/CityBuilderBits](Samples/Demo/Assets/Environment/KayKit/CityBuilderBits/LICENSE.txt) | Kay Lousberg（ https://www.kaylousberg.com ） | [CC0](Samples/Demo/Assets/Environment/KayKit/CityBuilderBits/LICENSE.txt) | https://github.com/KayKit-Game-Assets/KayKit-City-Builder-Bits-1.0 | なし（glTF だけを置いた） |

歩行のモーションの元のデータセットの論文: Makito Kobayashi, Chen-Chieh Liao, Keito Inoue, Sentaro Yojima, Masafumi Takahashi, "Motion Capture Dataset for Practical Use of AI-based Motion Editing and Stylization"（ https://arxiv.org/abs/2306.08861 ）。

歩行の変換に使ったスクリプトと、元の BVH は [Tools/AssetConvert](Tools/AssetConvert/README.md) にある。元の BVH も CC BY-NC 4.0。

資材を足したときは、この表に 1 行足す。このとき、資材のフォルダに、ライセンスの原文を置く。原文の代わりに、原文の URL を書いたファイルを置いてもよい。
