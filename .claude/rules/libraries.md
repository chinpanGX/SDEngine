---
paths:
  - "External/**"
  - ".gitmodules"
  - "Cpp.Common.props"
  - "Cpp.Packages.props"
  - "Cpp.Packages.targets"
  - "Directory.Packages.props"
  - "NuGet.config"
  - "**/packages.config"
  - "**/*.vcxproj"
  - "**/*.csproj"
---

# 利用ライブラリ

使っている外部ライブラリの一覧と、足し方・版の上げ方。**ライブラリを足す、外す、版を変えるときは、この表を一緒に書き換える。**

- 何を使うかの決定は `work/1次情報/草案/03_decisions.md` と `work/1次情報/決定記録.md`（D-ENV-05、D-ENG-02、D-ENG-05、D-ENG-08、D-ENG-14、D-ENG-15、D-ENG-16、D-ENG-17、D-EDT-07、Q-EDT-09、D-ENG-56、D-PH-15、D-GI-11、D-PH-37）。決まっていないライブラリは入れずに報告する。
- 入れ方: DirectX 系は NuGet、それ以外の C++ は git submodule、C# は NuGet（D-ENV-05）。
- 版は、入れるときの最新の安定版にする。

## C++（NuGet。DirectX 系）

| ライブラリ | パッケージ | 版 | 導入日 | 使い道 | 補足 |
|---|---|---|---|---|---|
| Agility SDK | `Microsoft.Direct3D.D3D12` | 1.620.2 | 2026-11-21 | D3D12 本体（D-ENG-02） | dll は exe の隣の `D3D12/` にコピーされる |
| DXC | `Microsoft.Direct3D.DXC` | 1.9.2609.5 | 2026-11-21 | HLSL のコンパイル（D-ENG-03） | `dxcompiler.dll` と `dxil.dll` は exe の隣にコピーされる |
| DirectXTex | `directxtex_desktop_win10` | 2026.5.8.1 | 2026-11-21 | DDS と PNG の読み込み。PNG の書き出し（画像テストの候補。`Asset::SaveImagePng`。FR-RHI-02） | 静的ライブラリ |
| WinPixEventRuntime | `WinPixEventRuntime` | 1.0.240308001 | 2026-11-21 | PIX のマーカー | `WinPixEventRuntime.dll` は exe の隣にコピーされる |

## C++（git submodule。`External/`）

| ライブラリ | フォルダ | 版 | 導入日 | 使い道 | ビルド |
|---|---|---|---|---|---|
| doctest | `External/doctest` | v2.5.3 | 2026-11-20 | 単体テスト | ヘッダだけ |
| D3D12 Memory Allocator | `External/D3D12MemoryAllocator` | v3.3.0 | 2026-11-21 | GPU メモリの確保 | `RenderHardwareInterface` が `D3D12MemAlloc.cpp` をビルドする |
| EnTT | `External/entt` | v4.0.0 | 2026-11-21 | ECS（D-ECS-02） | ヘッダだけ |
| cgltf | `External/cgltf` | v1.15 | 2026-11-21 | glTF の読み込み | ヘッダだけ。`CGLTF_IMPLEMENTATION` を 1 か所で定義する（未設定） |
| meshoptimizer | `External/meshoptimizer` | v1.3 | 2026-11-21 | メッシュの最適化。FBX の頂点をまとめる（`generateVertexRemap`。FR-PRJ-06）。ほかの機能は、使うときに足す | `Asset` が `allocator.cpp` と `indexgenerator.cpp` をビルドする。ほかの `.cpp` は未設定 |
| ufbx | `External/ufbx` | v0.23.1 | 2026-11-23 | FBX の読み込み（D-ENG-16。FR-PRJ-06）。ライセンスは MIT とパブリックドメインの選択（`LICENSE`。2026-11-23 に確かめた）。NFR-08 の台帳には載せない（D-AST-11） | `Asset` が `ufbx.c` を C としてビルドする（警告は出さない設定） |
| nlohmann/json | `External/json` | v3.12.0 | 2026-11-21 | JSON。使い道は、通信のメッセージ、型情報（`protocol.json`、`schema.json`）など。Scene と Profile は、D-ENG-59 で YAML にしたので使わない | ヘッダだけ（`single_include`） |
| Dear ImGui | `External/imgui` | v1.93.0-docking | 2026-11-21 | ビューポート内の UI（D-ENG-08） | RenderPipeline で `imgui.cpp`、`imgui_draw.cpp`、`imgui_tables.cpp`、`imgui_widgets.cpp` をビルド（FR-SV-02）。描画は、自前のバックエンド（`RenderPipeline/ImGui/ImGuiRenderer`）。公式の `backends/` は使わない |
| ImGuizmo | `External/ImGuizmo` | master の 105e4fd | 2026-11-21 | ギズモ（D-ENG-08） | RenderPipeline で `ImGuizmo.cpp` をビルドする（D-ENG-52。警告は出さない設定）。新しいタグが無いので、コミットで固定した |
| rapidyaml | `External/rapidyaml` | v0.16.0 | 2026-11-21 | YAML を読む: `.meta`（D-ENG-14）と、アセットの本体（Scene、Volume Profile、Material、Render Pipeline Asset。D-ENG-59） | `Asset` が `.cpp` をビルドする（同梱の c4core を含む） |
| miniaudio | `External/miniaudio` | 0.11.26 | 2026-12-28 | 音の装置への出力（WASAPI）。混ぜる処理は自前で、`ma_engine` は使わない。ライセンスはパブリックドメインと MIT-0 の選択（`LICENSE`。2026-12-28 に確かめた） | `Audio` が `MiniaudioImplementation.cpp` で `MINIAUDIO_IMPLEMENTATION` を定義してビルドする（警告は出さない設定）。ヘッダの場所と `MA_` の定義は、`Audio.vcxproj` だけに書く |
| libogg | `External/ogg` | v1.3.6（`be05b13e`） | 2026-12-28 | Ogg のページを読む。libvorbis が使う。ライセンスは BSD-3-Clause（`COPYING`。2026-12-28 に確かめた） | `Audio` が `src/bitwise.c` と `src/framing.c` を C としてビルドする（警告は出さない設定）。ヘッダの場所は、`Audio.vcxproj` だけに書く |
| libvorbis | `External/vorbis` | v1.3.7（`0657aee6`） | 2026-12-28 | OGG（Vorbis）の音を波形に直す。ライセンスは BSD-3-Clause（`COPYING`。2026-12-28 に確かめた） | `Audio` が、読むのに要る `lib/` の `.c` を C としてビルドする（警告は出さない設定）。書き出し（`vorbisenc.c`）、試験用、`lookup.c` は入れない。ヘッダを読むのは `VorbisReader.cpp` だけ。位置を移す関数（`ov_pcm_seek`）は、解放したメモリを使う不具合があるので使わない。切れたファイルは短い音として開くので、読む前に Ogg のページの CRC を確かめる（`AudioClipData::Load`） |
| NVIDIA FLIP（LDR-FLIP） | `External/flip` | v1.6 の 7967578 | 2026-11-29 | 画像比較の CLI の FLIP の平均（`Core/ImageCompare` の `ComputeFlipMean()`。アップスケーラの選択 FR-RND-08。D-GI-11、D-PH-37）。BSD-3-Clause（`LICENSE`。2026-11-23 に確かめた）。テストの期待値 `Tests/Data/Flip/expected.json` は、固定したコミットの `src/tests/test.py` の `expected_ldr_mean` を写した（FR-RND-08 の決めたこと 8） | ヘッダだけ（`src/cpp/FLIP.h`）。公式のリポジトリ https://github.com/NVlabs/flip にタグが無いので、コミットで固定した |
| Jolt Physics | `External/JoltPhysics` | v5.7.0 | 2026-12-28 | 物理（D-PHY-01）。MIT（`LICENSE`。2026-12-28 に確かめた） | `Physics` が `Jolt/` の `.cpp` 153 個を全部ビルドする（警告は出さない設定。Debug だけ `JPH_DEBUG` を定義する） |

- **Jolt Physics のヘッダの場所は、`Cpp.Common.props` に書かない。** `Runtime/Physics/Physics.vcxproj` だけに書く。ほかの層が Jolt を include すると、ビルドが失敗する。Jolt を include してよいのは、`Runtime/Physics` の `.cpp` だけ（`Tests/Check-JoltInclude.ps1`）。配るエディタの一式が、`Runtime/` の全部の `.h` を含むため。
- 「`.cpp` のビルドは未設定」のものは、ヘッダの場所だけを `Cpp.Common.props` に通してある。`.cpp` をどのプロジェクトでビルドするかは、そのライブラリを使う機能を作るときに決める。決めたら、この表を書き換える。
- **rapidyaml は、エラーを例外でしか受けられない**（`RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS` を定義してある）。rapidyaml を呼ぶ関数の中だけで、`try` / `catch` する。捕まえたエラーは、戻り値に変えて返す（[coding-style.md](coding-style.md) の例外の項。D-ENG-14、D-ENG-24）。

## C#（NuGet）

| ライブラリ | パッケージ | 版 | 導入日 | 参照するプロジェクト | 使い道 |
|---|---|---|---|---|---|
| CommunityToolkit.Mvvm | `CommunityToolkit.Mvvm` | 8.4.2 | 2026-11-21 | `Editor.Core` | MVVM |
| AvalonDock | `Dirkster.AvalonDock` | 5.0.2 | 2026-11-21 | `Editor` | ドッキング（D-EDT-07） |
| AvalonDock の MVVM 連携 | `Dirkster.AvalonDock.Mvvm.CommunityToolkit` | 5.0.2 | 2026-11-21 | `Editor` | AvalonDock と CommunityToolkit.Mvvm の連携 |
| AvalonDock のレイアウトの XML 保存 | `Dirkster.AvalonDock.Serializer.Xml` | 5.0.2 | 2026-11-23 | `Editor` | ドッキングのレイアウトの保存と復元（`XmlLayoutSerializer`。FR-EDT-04）。AvalonDock 5.0 でレイアウトの保存が本体から別のパッケージに分かれた。AvalonDock の一部として使う（D-EDT-07） |
| AvalonDock の VS2013 テーマ | `Dirkster.AvalonDock.Themes.VS2013` | 5.0.2 | 2026-11-23 | `Editor` | ドッキングのテーマ。`Vs2013DarkTheme` を基にして、D-EDT-08 の色で上書きする（`Editor/Editor/Themes/AvalonDockTheme.xaml`。Q-EDT-09、FR-EDT-06）。AvalonDock の一部として使う（D-EDT-07） |
| FlaUI | `FlaUI.Core`、`FlaUI.UIA3` | 5.0.0 | 2026-11-23 | `Editor.UiTests` | UI 自動化。xUnit から本物の Editor.exe を起動して操作する（D-ENG-17、`Tests/Editor.UiTests/`、L2）。MIT |
| MCP の C# SDK | `ModelContextProtocol` | 2.5.0 | 2026-12-18 | `Editor.Mcp` | MCP サーバー。AI の道具に Editor.Cli の命令をツールとして見せる。通信は標準入出力（D-EDT-59）。Apache-2.0 |
| VYaml | `VYaml` | 1.6.1 | 2026-11-21 | `Editor.Core` | YAML の読み書き: `.meta`（D-ENG-15）と、アセットの本体（Scene、Volume Profile、Material、Render Pipeline Asset。D-ENG-59） |
| xUnit | `xunit`、`xunit.runner.visualstudio`、`Microsoft.NET.Test.Sdk` | 2.9.3、4.0.1、18.12.0 | 2026-11-20 | `Editor.Tests` | 単体テスト |

## Rust（cargo）

`Tools/MarkdownViewer/` の道具（D-DOC-133）。Rust の版は `Tools/MarkdownViewer/rust-toolchain.toml`（1.100.0、`aarch64-pc-windows-msvc`）で固定する。クレートの版は、`Cargo.toml` に書く。`Cargo.lock` を Git に入れて、版を固定する。使わない依存は、cargo の警告（`unused_dependencies`）になる。そのため、依存は、使う要件で `Cargo.toml` に足す。足したら、この表に移す。

| クレート | 版 | 導入日 | 使い道 |
|---|---|---|---|
| ammonia | 4.2.6 | 2026-12-10 | 本文の HTML から、許した要素と属性のほかを消す（FR-DOC-02） |
| axum（既定の機能を外し、`http1`、`tokio`） | 0.8.9 | 2026-12-10 | 手元のサーバー（`serve`）の HTTP（FR-DOC-07） |
| clap（`derive`） | 4.6.10 | 2026-12-09 | 引数（`serve`、`build`）を読む（FR-DOC-11） |
| notify | 8.2.2 | 2026-12-10 | 手元のサーバー（`serve`）が、見せるフォルダの変更を監視する（FR-DOC-08） |
| pulldown-cmark（`html`） | 0.13.6 | 2026-12-10 | Markdown を本文の HTML にする（FR-DOC-01） |
| tokio（`net`、`rt-multi-thread`、`sync`） | 1.54.1 | 2026-12-10 | 手元のサーバー（`serve`）の非同期の実行と待ち受け（FR-DOC-07）。変更の知らせを配る（FR-DOC-08） |
| tokio-stream（既定の機能を外し、`sync`） | 0.1.19 | 2026-12-10 | 変更の知らせを Server-Sent Events の流れにする（FR-DOC-08） |

## 入れる予定

使うことが決まっていて、まだ入れていないもの（D-ENG-56）。入れたら、上の表に移す。移したら、版と導入日を書く。

| ライブラリ | 入れ方 | 使い道 | 決定 | 補足 |
|---|---|---|---|---|
| ufbx | git submodule（`External/`） | FBX の読み込み | D-ENG-16 | 入れる前に、ライセンスを確かめる。ライセンスは、この表に書く（NFR-08 の台帳には載せない。D-AST-11） |
| AvalonDock の VS2013 テーマ | C# の NuGet（`Dirkster.AvalonDock.Themes.VS2013`） | VS2013 Dark を基にして、D-EDT-08 の色で上書きするテーマ | Q-EDT-09 | |
| serde、tracing（tracing-subscriber） | Rust のクレート | 設定の読み書き、ログ | D-DOC-133 | 同上 |
| highlight.js、Mermaid、KaTeX | 版を固定したファイルを `Tools/MarkdownViewer/assets/vendor/` に置いて同梱する。CDN から読まない | コードの色付け、図、数式 | D-DOC-133 | highlight.js 11.12.0（BSD-3-Clause）、Mermaid 12.4.1（MIT）、KaTeX 0.19.1（MIT）。ファイルと取り方は `Tools/MarkdownViewer/assets/vendor/README.md` |

## 足し方と、版の上げ方

**足す、外す、版を変えるときは、`Tools/ThirdPartyNotices.json` も書き換える。** 配布物に入れるライセンスのまとめ（`ThirdPartyNotices.txt`）は、この一覧から作る（`Tools/New-ThirdPartyNotices.ps1`）。配るかどうか（`in`）、ライセンスのファイル、submodule のコミットを書く。漏れは `Tests/Check-ThirdPartyNotices.ps1` が見つける。

**C++ の NuGet**。`.vcxproj` は、`PackageReference` に正式には対応していない。そのため、`packages.config` を使う。

1. 版を 3 か所に書く: `Cpp.Packages.props`、`Runtime/Runtime/packages.config`、`Tests/Runtime.Tests/packages.config`。
2. 新しいパッケージは、`Cpp.Packages.props` にヘッダの場所を、`Cpp.Packages.targets` にパッケージの `.targets` の読み込みを足す。
3. 復元先は `packages/`（`NuGet.config`。Git には入れない）。Visual Studio はビルドの前に復元する。コマンドラインは `Tests\RunTests.bat` と `Tools\RunEditor.bat` が復元する。

**git submodule**

1. `git submodule add <URL> External/<名前>` のあと、タグを checkout する。そして、`git add External/<名前>` する。
2. ヘッダの場所を `Cpp.Common.props` の `AdditionalIncludeDirectories` に足す。miniaudio、libogg、libvorbis は、`Runtime/Audio/Audio.vcxproj` に書く。ほかの層から include させないため。
3. clone したあとは `git submodule update --init --recursive`。rapidyaml は、中に submodule を持つ。

**C# の NuGet**

1. 版は `Directory.Packages.props` に書く。`.csproj` には `Version` を書かない（[csharp-editor.md](csharp-editor.md)）。

## 確認

- `Tests\RunTests.bat` を Debug と Release で通す（[build-and-test.md](build-and-test.md)）。
- ライブラリごとに include とリンクだけを確かめるテストは置かない。ライブラリは、それを使う機能のテストで確かめる。ビルドの構成の確認（Agility SDK のヘッダの順番、docking 版の Dear ImGui）は `Tests/Runtime.Tests/BuildConfiguration.cpp` に置く。
