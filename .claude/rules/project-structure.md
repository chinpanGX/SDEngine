---
paths:
  - "*.slnx"
  - "*.props"
  - "*.targets"
  - "**/*.vcxproj"
  - "**/*.csproj"
  - "Runtime/**"
  - "Editor/**"
  - "Tests/**"
  - "Samples/**"
---

# プロジェクト構成

構成を変えるときは、このファイルを先に書き換える。環境は [開発環境.md](../../work/開発環境.md) にある。

## 1. 方針

- **ソリューションは 1 つ。** C++ と C# を同じ出力フォルダに出す。
- **C++ は層ごとの静的ライブラリに分ける。** 変更した層とその上だけが再ビルドされる。下の層が上の層を参照する誤りを、ビルドエラーにできる。
- **exe とスクリプトの DLL は、エンジンの DLL `SDEngine.dll` を使う。** `SDEngine.dll` は、層の静的ライブラリから作る。exe は、層の静的ライブラリを直にリンクしない。プロセスの中の型の表（TypeRegistry、ComponentRegistry、SystemRegistry）を 1 つにするため。
- **C# は画面と、画面に依存しない部分に分ける。** 後者を xUnit でテストする。
- **最初は小さく作る。** 分けすぎない。ビルドが遅くなったら測ってから調整する。

## 2. フォルダ

```text
SDEngine.slnx                 ソリューション（1 つ）
global.json                   .NET 10 に固定
Directory.Build.props         共通のビルド設定（C++ と C#）
Directory.Packages.props      C# の NuGet の版
Cpp.Common.props              C++ の共通設定
Cpp.Packages.props            C++ の NuGet（DirectX 系）の版と、ヘッダの場所。すべての C++ プロジェクトが読む
Cpp.Packages.targets          C++ の NuGet の lib のリンクと dll のコピー。exe のプロジェクトだけが読む
Cpp.Utf8.manifest             C++ の exe を UTF-8 モードで動かすマニフェスト。Cpp.Common.props が exe に埋め込む
NuGet.config                  C++ の NuGet の復元先を packages/ にする
packages/                     C++ の NuGet の復元先。Git には入れない
External/                     git submodule（EnTT、D3D12MA、doctest など）
Runtime/                      C++。層の役割は §3
  Core/                       Result、Assert、終了の処理（TerminateHandler、FatalError）、StartThread、文字列の変換、StringHash、StandardHeaders.h（各 pch.h が読む）もここ
  RenderHardwareInterface/
  RenderGraph/
  Asset/
  Audio/                      音の層。声を混ぜて、装置に出す。miniaudio と libvorbis を包む
  Physics/                   物理。Jolt Physics を包む。Jolt のヘッダを読むのは、ここの .cpp だけ
  Scene/                      Particles/ に、Particle System の部品、粒の計算、再生、スクリプトの入り口
  RenderPipeline/             Particles/ に、粒用の材質と粒の描画
  EditorLink/
  SDEngine/                   SDEngine.dll のプロジェクト。層の静的ライブラリをまとめる
  Runtime/                    Runtime.exe。main と組み立てだけ
  Shaders/                    HLSL。ビルドで Build/bin/<構成>/Shaders/ にコピーし、ホットリロードはここを見張る
  Resources/                  エンジンが使うデータ（ポストプロセスのテクスチャ、内蔵のフォントなど）
Editor/
  Editor/                     Editor.exe（WPF）。画面だけ。機能ごとのフォルダに分ける。Fonts/ に同梱のフォントとアイコン
  Editor.Core/                クラスライブラリ。ViewModel、コマンド、Undo、メッセージ。機能ごとのフォルダは Editor と同じ
    Protocol/                 メッセージの定義（protocol.json、schema.json）。Generated/ に生成した C#。ビルドの後工程は Build/ に書いて L1 がここと比べ、ここは `Tools/sd.ps1 protocol` で書き直す
  Hub/                        Hub.exe（WPF）。プロジェクトの一覧、作成、Editor.exe の起動の画面だけ。ViewModel は Editor.Core の Hub/
  Editor.Cli/                 Editor.Cli.exe。エディタの操作をコマンドで行う
  Editor.Mcp/                 Editor.Mcp.exe。Editor.Cli の命令を MCP のツールとして出す
Tests/
  Runtime.Tests/              doctest の exe。ライブラリごとにフォルダを分ける
  Editor.Tests/               xUnit。フォルダはエディタの機能ごと
  Editor.Windows.Tests/       xUnit。WPF に依存する部分（Editor、Hub）のテスト
  Editor.UiTests/             UI 自動化（FlaUI）と、プロセスをまたぐ統合テスト
  VisualCapture/              ビジュアルテストの撮り手の exe。エディタと同じ経路（SceneSerializer、Runtime.exe の editor モード、CaptureFrame）で画像を撮る。出力は Build/visualcapture/。エディタの項目（`kind` が `editor`）は、パネルを WPF の `RenderTargetBitmap` で撮る
  Data/<機能>/                C++ と C# で共有するテスト用のデータ。Sponza/ の本体は Tools/GetSponza.ps1 で取り、Git に入れない。`.meta` だけを入れる
  Scenes/                     テストシーン（<名前>.scene）。visual/ にビジュアルテストの項目の JSON
  Images/                     Visual/ にビジュアルテストの golden と manifest.json。Reference/ に SCGI の精度テストの基準の pfm
  tolerances.json             画像テストの許容値
  RunTests.bat                L0〜L2 をまとめて実行し、結果を 1 つのテキストに出す
Samples/
  Demo/                       デモのプロジェクト。`--project` と `--project-dir` が無いとき、開発のツリーではここを開く。配るエディタの一式には入れない
    Assets/                   デモの資材。エンジンとエディタが読むファイルだけを置く。Git にそのまま入れる（LFS は使わない）
      Characters/             キャラクター（VRM）
      Motions/                モーション（.vrma）
      Environment/            背景（glTF）
      Scenes/                 デモのシーン
      Scripts/                デモのスクリプト（C++。Time Of Day など）
      Tests/                  デモのスクリプトのテスト（テスト用のアセンブリ）
      Settings/               Render Pipeline Asset（.renderpipeline）
      VisualTests/<機能>/     ビジュアルテストのシーン、Volume Profile、Render Pipeline Asset。資材は VisualTests/Data/。ゲームの一式（build player）には入れない
Tools/                        開発用のスクリプトと道具。使い方は各スクリプトの先頭と、build-and-test.md、test-tools.md
  sd.ps1                      よく使うコマンドの入口
  Docs/                       work/ の文書を扱うスクリプト（wiki.md）
  AssetConvert/               資材の変換と検証のスクリプト（Python）。変換の元のファイル（BVH）も置く
  ProtocolGen/                メッセージの定義から C# を生成するツール（C# のコンソール）
  MarkdownViewer/             Markdown の閲覧と公開の道具（Rust）。ソリューションに入れず、エンジンのどのプロジェクトにも依存しない。版は rust-toolchain.toml で固定
Build/                        出力。Git には入れない
  bin/<Configuration>/        Runtime.exe、Editor.exe、Hub.exe、SDEngine.dll、D3D12/（Agility SDK）を同じ場所に出す
  lib/<Configuration>/        C++ の静的ライブラリと、SDEngine.dll のインポートライブラリ SDEngine.lib
  tests/<Configuration>/      テストの exe と dll（Runtime.Tests.exe、Editor.Tests.dll）
  obj/<project>/              中間ファイル
  Captures/                   PIX のキャプチャ
  test-results.txt            RunTests.bat の要約
  test-log.txt                RunTests.bat の全ログ
  markdown-viewer/            MarkdownViewer の cargo の出力
  dist/                       配るエディタの一式（Tools/New-EditorPackage.ps1 が作る）
```

## 3. 依存の向き

矢印は「参照する」向き。上から下へだけ参照する。

```mermaid
flowchart TD
    subgraph CPP["Runtime（C++）"]
        RT["Runtime.exe"]
        DLL["SDEngine.dll<br/>すべての層をまとめる"]
        EL["EditorLink"]
        RP["RenderPipeline"]
        SC["Scene"]
        AS["Asset"]
        AU["Audio"]
        PH["Physics"]
        RG["RenderGraph"]
        RenderHardwareInterface["RenderHardwareInterface"]
        CORE["Core"]
    end
    subgraph CS["Editor（C#）"]
        HUB["Hub.exe"]
        ED["Editor.exe"]
        MCP["Editor.Mcp.exe"]
        CLI["Editor.Cli.exe"]
        EC["Editor.Core"]
    end
    RT --> DLL
    DLL --> EL
    DLL --> PH
    EL --> RP
    EL --> SC
    EL --> AU
    RP --> RG
    RP --> AS
    RG --> RenderHardwareInterface
    RenderHardwareInterface --> CORE
    SC --> AS
    SC --> PH
    SC --> AU
    AS --> CORE
    DLL --> AU
    PH --> CORE
    AU --> CORE
    HUB --> ED
    HUB --> EC
    ED --> EC
    MCP --> CLI
    CLI --> EC
    ED -. "TCP/IP のメッセージ（プロジェクト参照ではない）" .-> EL
```

| 層 | 役割 | 参照先 |
|---|---|---|
| Core | 基盤。ログ、メモリ、数学、Reflection、Platform（窓・入力・ファイル監視） | なし |
| RenderHardwareInterface | D3D12 の薄いラッパー（デバイス、キュー、bindless、D3D12MA、DXR） | Core |
| RenderGraph | パスをどう実行するか。依存、バリア、一時リソース、GPU タイマ | RenderHardwareInterface |
| Asset | アセットの管理。GUID と `.meta`、glTF・DDS・PNG・シェーダ・YAML（`.meta`、シーン、アセットの本体）の読み込み、ホットリロード。CPU 側のデータだけを返す | Core |
| Audio | 音。声（鳴っている音 1 つ）を作り、混ぜて、音の装置に出す。miniaudio と libvorbis（`.ogg` を読む。libogg を使う）を包む。miniaudio と libvorbis のヘッダを読むのは、この層の `.cpp` だけ | Core |
| Physics | 物理の世界。Jolt Physics を包む。形（箱、球、カプセル）を作る、体を足す、消す、1 刻み進める、体の位置と速度を読み書きする、線と形で検索する、1 刻みで触れていた形の組の一覧を返す。Jolt のヘッダを読むのは、この層の `.cpp` だけ（`Tests/Check-JoltInclude.ps1` が検査する）。計算は、呼んだスレッドだけで行う | Core |
| Scene | 1 つのシーンの実行時の中身。ECS の world（EnTT）とコンポーネント（`Volume` を含む）。Asset が返したシーンの CPU のデータから world を作る。音のアセットを引く入口（`Scene/Audio/AudioClipProvider.h`）を持つ。物理の部品（Rigidbody、Collider）を Physics の体に写し、再生中に 1 刻みずつ進める | Asset、Physics、Audio、Core |
| RenderPipeline | 何を描くか。パスの並び、Volume（`VolumeParameter`、`VolumeProfile`、`VolumeManager` など）、Renderer Feature、Surface Cache GI、ポストプロセス、ImGui と ImGuizmo のビルド。アセットの GPU への転送 | RenderGraph、RenderHardwareInterface、Asset |
| EditorLink | エディタとつなぐランタイム側。通信とネットワークのスレッド、メッセージの適用、エディタ用のビュー、カメラ、ピッキング、ギズモの操作 | Scene、RenderPipeline、RenderGraph、Asset、Audio、Core |
| SDEngine.dll | エンジンの DLL。中身は上のすべての層 | 上のすべての層 |
| Runtime.exe | `main` と組み立て。Scene から RenderPipeline への受け渡し | SDEngine.dll |
| Editor.Core | ViewModel、コマンド、Undo、メッセージ | なし（画面に依存しない） |
| Editor.exe | WPF の画面 | Editor.Core |
| Hub.exe | プロジェクトの一覧と作成の画面。`Editor.exe` への参照は、テーマを使うためと、同じフォルダに出すため。プロジェクトは、別プロセスの `Editor.exe` で開く | Editor.exe、Editor.Core |
| Editor.Cli.exe | エディタの操作のコマンド | Editor.Core |
| Editor.Mcp.exe | MCP サーバー | Editor.Cli |
| Tests | 対応する層のテスト。C++ のテストは `SDEngine.dll` を使う | 対応する層 |

- **Scene:** シーンは、`.scene` に Unity と同じ YAML で保存する単位。複数シーンの同時編集は持たない。ゲームロジックのスクリプトは、スクリプトの DLL に置く。
- **ECS:** コンポーネントは、データだけ。処理は、システムが持つ。エディタでは Unity と同じ名前のコンポーネントとして見える。
- **Asset を Scene から分ける理由:** RenderPipeline が、Scene を参照せずにシェーダ、テクスチャ、メッシュを読み込めるようにするため。Scene は、アセットを GUID で参照する。
- **RenderPipeline は Scene を参照しない。** Scene から RenderScene のスナップショットを取り出す形にする。Runtime.exe が両方をつなぐ。
- **上向きの参照は作らない。** 作ったらビルドエラーにする（プロジェクト参照を書かない）。
- Editor と Runtime はプロジェクトとして参照しない。別プロセスで、TCP/IP のメッセージだけでつなぐ。

## 4. ビルドの設定

**C++（`Cpp.Common.props`、`Directory.Build.props`）**

- C++23、`/permissive-`、`/utf-8`、`/W4`、`/MP`（並列コンパイル）
- 層ごとに**プリコンパイルヘッダ**（`pch.h`）を持つ。`d3d12.h` と標準ライブラリはここに集める
- **ヘッダの規律:** `d3d12.h` を include するヘッダは RenderHardwareInterface の内側に閉じ込める。公開ヘッダは前方宣言を使う
- Unity ビルド（複数の .cpp をまとめる方式）は使わない。必要になってから測って入れる
- スクリプトの DLL は、ゲームのプロジェクトの `Library/ScriptAssemblies/` に出す。テスト用のアセンブリ（asmdef の `testAssembly` が真）の DLL は、`Library/TestAssemblies/` に出す

**C#（`Directory.Build.props`、`Directory.Packages.props`）**

- `net10.0`（Editor は `net10.0-windows`）、`Nullable` 有効、`TreatWarningsAsErrors`
- NuGet の版は `Directory.Packages.props` に集める（中央管理）

**C++ の NuGet（`Cpp.Packages.props`、`packages.config`）**

利用ライブラリの一覧と版、足し方は [libraries.md](libraries.md)。

- DirectX 系（Agility SDK、DXC、DirectXTex、WinPixEventRuntime）は、`packages.config` で入れる。`.vcxproj` が、`PackageReference` に正式には対応していないため。
- `packages.config` は exe のプロジェクト（`Runtime/Runtime/`、`Tests/Runtime.Tests/`）に置く。版を変えるときは、この 2 つと `Cpp.Packages.props` の 3 か所を合わせる。
- 復元は、Visual Studio ではビルドの前に自動で行われる。コマンドラインでは `Tests\RunTests.bat` が最初に行う（`msbuild -t:Restore -p:RestorePackagesConfig=true`）。
- git submodule のライブラリは、ヘッダの場所を `Cpp.Common.props` に書く。miniaudio、libogg、libvorbis は、`Runtime/Audio/Audio.vcxproj` に書く。ほかの層から include させないため。

## 5. ビルドの呼び出し

テストと絞り方は [build-and-test.md](build-and-test.md) にある。

| 対象 | コマンド | 注意 |
|---|---|---|
| よく使うコマンドの入口 | `Tools/sd.ps1 <build または test または editor または runtime または docs または protocol または scene> [Debug または Release]` | Developer PowerShell でなくてもよい。`Tools/sd.ps1 help` で一覧が出る |
| ビルドしてエディタを起動 | `Tools\RunEditor.bat [Debug または Release] [nobuild]` | NuGet の復元、Runtime.exe と Editor.exe のビルドのあと、Editor.exe を起動する。テストは実行しない。`nobuild` を付けると、ビルドせずに起動する |
| C++ のプロジェクト | `msbuild <.vcxproj> -p:Configuration=Debug -p:Platform=ARM64`（`vcvarsarm64.bat` のあと） | |
| C# のプロジェクト | `dotnet build <.csproj> -c Debug` | `dotnet build` は `.vcxproj` をビルドできない。ソリューション全体には使わない |
| MarkdownViewer（Rust） | `Tools/MarkdownViewer/` で `cargo build`（対象は `aarch64-pc-windows-msvc` だけ） | `cargo` は rustup で入れる（[開発環境.md](../../work/開発環境.md) の §3）。`RunTests.bat` の L0 と L1 が実行する |
| ソリューション全体 | `msbuild SDEngine.slnx -restore -p:RestorePackagesConfig=true -p:Configuration=Debug -p:Platform=ARM64` | Visual Studio の「.NET デスクトップ開発」ワークロードが要る（入れ方は [開発環境.md](../../work/開発環境.md) の §3）。無いと、C# の SDK を解決できない |

- x64 は、今はビルドしない。構成は残す。コマンドは [test-tools.md](test-tools.md) の「x64 に戻すとき」にある。
- **RunTests.bat はソリューション全体ではなくプロジェクトごとにビルドする。** Visual Studio のワークロードに依存しないため。

## 6. IDE

- **Visual Studio 2026 Community** を使う。C++ と C# の両方をこの IDE で扱う。
- 2 プロセス（Editor.exe と Runtime.exe）は、複数のスタートアッププロジェクトで同時にデバッグする。

## 7. 作ったあとの確認

| # | 確認 | 結果 |
|---|---|---|
| 3 | Visual Studio でソリューションが開け、Runtime と Editor を同時に起動できる | **未確認**（人間が Visual Studio で確かめる） |
| 4 | `Tests\RunTests.bat` が、doctest と xUnit のテストを実行して通る（Debug と Release） | わざと壊して確かめる。C++ と C# の両方が FAIL になり、終了コードが 1 になること |

## 8. 未確定

| 論点 | 今の扱い |
|---|---|
| C++ の警告をエラーにするか（`/WX`） | 付けない。`RunTests.bat` が自分のコードの警告を数え、1 つでもあれば L0 を FAIL にする |
| 1 つの doctest exe か、ライブラリごとの exe か | 1 つ（プロジェクトが増えない）。リンクが遅くなったら分ける |
