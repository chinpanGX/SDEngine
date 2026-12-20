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
  - "Assets/**"
---

# プロジェクト構成

| 項目 | 内容 |
|---|---|
| 版 | v0.4（2026-11-20: `Assets/` と `Tools/AssetConvert/` を追加）（2026-11-22: EditorLink と、テスト、データ、ツールの置き場所を足した。D-ENG-52、D-TST-09）（2026-11-22: `Runtime/Shaders/Luts/` と `Tests/RunTests.TrxSummary.ps1` を足した。作業の計画の決めたこと（FR-PP-07、FR-TST-03）。D-PH-15）（2026-11-22: シーンとアセットの本体を Unity と同じ YAML にし、テストシーンを `<名前>.scene` に、Render Pipeline Asset を `.renderpipeline` にした。型情報の生成物の書き直しの手順を書いた。D-ENG-59、D-ENG-60、D-EDT-20）（2026-11-22: シーンの YAML は Asset が読んで CPU のデータを返し、Scene がそれでワールドを作る分担を書いた。D-ENG-61）（2026-11-23: `Runtime/Shaders/Luts/` と `Tools/OcioBake/` を消した。D-PP-08）（2026-12-18: エンジンの DLL `SDEngine.dll` と、スクリプトの DLL の出力先を足した。D-ENG-79） |
| 対象 | リポジトリの土台で作る、ソリューションとプロジェクトの構成 |
| 状態 | **作成済み**（2026-11-20）。変更するときは、このファイルを先に書き換える |
| 関連 | [1次情報/草案/03_decisions.md](../../work/1次情報/草案/03_decisions.md) の D-ENV、D-EDT-05。[開発環境.md](../../work/開発環境.md)。計画書 §3.1（レイヤ構成） |

## 1. 方針

- **ソリューションは 1 つ**（Q-EDT-08）。C++ と C# を同じ出力フォルダに出す。
- **C++ は層ごとの静的ライブラリ**に分ける。理由は、次のとおり。変更した層とその上だけが、再ビルドされる。下の層が上の層を参照する誤りを、プロジェクト参照でビルドエラーにできる。
- **C++ のライブラリは 7 個**（Core、RenderHardwareInterface、RenderGraph、Asset、Scene、RenderPipeline、EditorLink）。EditorLink は 2026-11-22 に足した（D-ENG-52）。
- **エンジンの DLL `SDEngine.dll`（DynamicLibrary）は、層ごとの静的ライブラリから作る**（D-ENG-79）。材料は、Runtime.exe が使う層の静的ライブラリ。層ごとの静的ライブラリと、層の間の依存の向きは、変えない。Runtime.exe、Runtime.Tests.exe、スクリプトの DLL は、`SDEngine.dll` を使う。exe は、層の静的ライブラリを直にリンクしない。理由は、プロセスの中の型の表を 1 つにするため（FR-SCR-01）。型の表は、TypeRegistry、ComponentRegistry、SystemRegistry。
- **C# は画面と、画面に依存しない部分に分ける。** 後者を xUnit でテストする（D-TST-06）。
- **最初は小さく作る。** 分けすぎない。ビルドが遅くなったら測ってから調整する（効果はまだ測っていない一般論）。

## 2. フォルダ

```text
SDEngine.slnx                 ソリューション（1 つ）
global.json                   .NET 10 に固定
Directory.Build.props         共通のビルド設定（C++ と C#）
Directory.Packages.props      NuGet の版を 1 か所にまとめる（C#）
Cpp.Common.props              C++ の共通設定
Cpp.Packages.props            C++ の NuGet（DirectX 系）の版と、ヘッダの場所。すべての C++ プロジェクトが読む
Cpp.Packages.targets          C++ の NuGet の lib のリンクと dll のコピー。exe のプロジェクトだけが読む
Cpp.Utf8.manifest             C++ の exe を UTF-8 モードで動かすマニフェスト（D-ENG-21）。Cpp.Common.props が exe に埋め込む
NuGet.config                  C++ の NuGet の復元先を packages/ にする
packages/                     C++ の NuGet の復元先。Git には入れない
External/                     git submodule（EnTT、D3D12MA、doctest など）
Runtime/
  Core/                       静的ライブラリ。ログ、メモリ、数学、Reflection、Platform（窓・入力・ファイル監視）。Result、Assert、終了の処理（TerminateHandler、FatalError）、StartThread、文字列の変換、StringHash、StandardHeaders.h（各 pch.h が読む）
  RenderHardwareInterface/    静的ライブラリ。D3D12 の薄いラッパー（デバイス、キュー、bindless、D3D12MA、DXR）
  RenderGraph/                静的ライブラリ。パスをどう実行するか（依存、バリア、一時リソース、GPU タイマ）
  Asset/                      静的ライブラリ。アセットの管理（GUID と .meta、glTF・DDS・PNG・シェーダの読み込み、YAML（`.meta` と、Unity と同じ形のアセットの本体。D-ENG-59）の読み込み、ファイル監視によるホットリロード）。Material と Render Pipeline Asset は CPU のデータ（`LitMaterialDesc` と同じ形の構造体）を返す（D-ENG-60）。シーンの YAML も Asset が読み、CPU のデータを返す（D-ENG-61）。CPU 側のデータだけ。GPU への転送は RenderPipeline が行う
  Scene/                      静的ライブラリ。1 つのシーン（`.scene` に Unity と同じ YAML で保存する単位。D-ENG-59）の実行時の中身。ECS の world（EnTT）とコンポーネント。Asset が読んだシーンの CPU のデータから world を作る（D-ENG-61）
  RenderPipeline/             静的ライブラリ。何を描くか（パスの並び、Volume、Renderer Feature、Surface Cache GI、ポストプロセス）。URP の RenderPipeline 相当
  EditorLink/                 静的ライブラリ。エディタとつなぐランタイム側（通信とネットワークのスレッド、メッセージの適用、エディタ用のビュー、カメラ、ピッキング、ギズモの操作）（D-ENG-52）
  Shaders/                    HLSL。ビルドで Build/bin/<構成>/Shaders/ にコピーし、ホットリロードはここを見張る（D-ENG-52）
  Runtime/                    Runtime.exe。main と組み立てだけ（D-ENG-52）
Editor/
  Editor/                     Editor.exe（WPF）。画面だけ。機能ごとのフォルダ（Inspector/、Project/、Console/、SceneView/、Hierarchy/、Debugger/）。Fonts/ に同梱のフォントとアイコン（D-ENG-52）
  Editor.Core/                クラスライブラリ。ViewModel、コマンド、Undo、メッセージ。機能ごとのフォルダは Editor と同じ
    Protocol/                 メッセージの定義（protocol.json、schema.json）。Generated/ に生成した C#（D-ENG-52）。ビルドの後工程は Build/ に書いて L1 がここと比べ、ここは `Tools/sd.ps1 protocol` で書き直す（D-EDT-20）
Tests/
  Runtime.Tests/              doctest の exe。ライブラリごとにフォルダを分ける
  Editor.Tests/               xUnit。フォルダはエディタの機能ごと
  Editor.UiTests/             UI 自動化（FlaUI）と、プロセスをまたぐ統合テスト（D-TST-09）
  VisualCapture/              ビジュアルテストの撮り手の exe。エディタと同じ経路（SceneSerializer、Runtime.exe の editor モード、CaptureFrame）で画像を撮る。出力は Build/visualcapture/（D-TST-37）。エディタの項目（`kind` が `editor`）は、`Editor` を参照し、パネルを WPF の `RenderTargetBitmap` で撮る
  Data/<機能>/                C++ と C# で共有するテスト用のデータ。Sponza/ の本体は Tools/GetSponza.ps1 で取り、Git に入れない。エディタの `AssetDatabase` と同じ形の `.meta` だけを入れる（D-TST-09、FR-ECS-04、D-ENG-74）
  Scenes/                     テストシーン（<名前>.scene。Unity と同じ YAML）（D-TST-09、D-ENG-59）
  Images/                     Visual/ にビジュアルテストの golden と manifest.json（D-TST-35）。Reference/ に SCGI の精度テストの基準の pfm（D-TST-40）
  tolerances.json             画像テストの許容値（D-TST-09）
  RunTests.bat                L0〜L2 をまとめて実行し、結果を 1 つのテキストに出す
  RunTests.TrxSummary.ps1     RunTests.bat が呼ぶ。xUnit の TRX を読み、合格、失敗、SKIP の数と SKIP の理由を出す（FR-TST-03。D-PH-15）
Assets/                       デモの資材（D-AST-05）。エンジンとエディタが読むファイルだけを置く。Git にそのまま入れる（LFS は使わない）
  Characters/                 キャラクター（VRM）
  Motions/                    モーション（.vrma）
  Environment/                背景（glTF）
  Scenes/                     デモのシーン（D-ENG-52）
  VisualTests/<機能>/         ビジュアルテストのシーン、Volume Profile、Render Pipeline Asset。資材は VisualTests/Data/。項目の JSON は Tests/Scenes/visual/、golden は Tests/Images/Visual/ に置く。ゲームの一式（build player）には入れない（D-TST-46、D-TST-50）
  Settings/                   Render Pipeline Asset（.renderpipeline）（D-ENG-52、D-ENG-60）
Tools/
  sd.ps1                      よく使うコマンドの入口（build、test、editor、runtime、docs、check）
  Format-Changed.ps1          変更した C++ のファイルを clang-format（Visual Studio に入っているもの）で整える。`-Check` で確かめるだけ
  Gen-CompileCommands.ps1     clangd 用の compile_commands.json（Git に入れない）をリポジトリの直下に作る。`.vcxproj` を変えたら作り直す
  RunEditor.bat               ビルドして、エディタを起動する
  AssetConvert/               資材の変換と検証のスクリプト（Python）。変換の元のファイル（BVH）も置く（D-AST-08）
  ProtocolGen/                メッセージの定義から C# を生成するツール（C# のコンソール）（D-ENG-52）
  GetSponza.ps1               Sponza を Tests/Data/Sponza/ に取ってくる（D-TST-09）
  New-EditorPackage.ps1       エディタを Release、Arm64（-Platform x64 なら x64）でビルドし、Build/dist/ に配る一式（フォルダと zip）を作る（D-EDT-49）
  MarkdownViewer/             Markdown の閲覧と公開の道具（Rust、cargo。D-DOC-133）。ソリューションに入れず、エンジンのどのプロジェクトにも依存しない。版は rust-toolchain.toml で固定
Build/                        出力。Git には入れない
  bin/<Configuration>/        Runtime.exe、Editor.exe、SDEngine.dll、D3D12/（Agility SDK。最初に導入）を同じ場所に出す
  lib/<Configuration>/        C++ の静的ライブラリと、SDEngine.dll のインポートライブラリ SDEngine.lib（D-ENG-79）
  tests/<Configuration>/      テストの exe と dll（Runtime.Tests.exe、Editor.Tests.dll）
  obj/<project>/              中間ファイル
  Captures/                   PIX のキャプチャ（D-ENG-52）
  test-results.txt            RunTests.bat の要約
  test-log.txt                RunTests.bat の全ログ
  markdown-viewer/            MarkdownViewer の cargo の出力（Tools/MarkdownViewer/.cargo/config.toml の target-dir）
  dist/                       配るエディタの一式（SDEngine-Editor-<コミットの短いハッシュ>/ と同じ名前の zip）（D-EDT-49）
```

## 3. 依存の向き

矢印は「参照する」向き。上から下へだけ参照する。

Runtime.exe は、層の静的ライブラリを、エンジンの DLL（`SDEngine.dll`）を通して使う。スクリプトの DLL も、`SDEngine.dll` を使う。層の間の向きは、図のまま（D-ENG-79）。

```mermaid
flowchart TD
    subgraph CPP["Runtime（C++）"]
        RT["Runtime.exe<br/>main と組み立て"]
        EL["EditorLink<br/>エディタとの通信、ビュー、ピッキング、ギズモ"]
        RP["RenderPipeline<br/>何を描くか"]
        SC["Scene<br/>ECS、コンポーネント"]
        AS["Asset<br/>GUID、読み込み、ホットリロード"]
        RG["RenderGraph<br/>パスをどう実行するか"]
        RenderHardwareInterface["RenderHardwareInterface<br/>D3D12 の薄いラッパー"]
        CORE["Core<br/>ログ、数学、Reflection、Platform"]
    end
    subgraph CS["Editor（C#）"]
        ED["Editor.exe<br/>WPF。画面だけ"]
        EC["Editor.Core<br/>ViewModel、コマンド、Undo"]
    end
    RT --> EL
    RT --> RP
    RT --> SC
    EL --> RP
    EL --> SC
    RP --> RG
    RP --> AS
    RG --> RenderHardwareInterface
    RenderHardwareInterface --> CORE
    SC --> AS
    AS --> CORE
    SC --> CORE
    ED --> EC
    ED -. "TCP/IP のメッセージ（プロジェクト参照ではない）" .-> EL
```

| 層 | 役割 | 参照先 |
|---|---|---|
| Core | 基盤。ログ、メモリ、数学、Reflection、窓・入力・ファイル監視 | なし |
| RenderHardwareInterface | D3D12 の薄いラッパー | Core |
| RenderGraph | パスの依存、バリア、一時リソース、GPU タイマ | RenderHardwareInterface |
| Asset | アセットの管理。GUID と .meta、読み込み、ホットリロード。シーンの YAML の読み込みも持つ（D-ENG-61）。CPU 側のデータだけ | Core |
| RenderPipeline | パスの並び、Volume（`VolumeParameter`、`VolumeProfile`、`VolumeManager` など）、Renderer Feature、GI、ポストプロセス、ImGui と ImGuizmo のビルド。アセットの GPU への転送 | RenderGraph、Asset |
| Scene | 1 つのシーンの実行時の中身。ECS の world とコンポーネント（`Volume` コンポーネントを含む）。Asset が返したシーンの CPU のデータから world を作る（D-ENG-61） | Asset、Core |
| EditorLink | エディタとつなぐランタイム側。通信とネットワークのスレッド、メッセージの適用、エディタ用のビュー、カメラ、ピッキング、ギズモの操作（D-ENG-52） | Scene、RenderPipeline、Core |
| Runtime.exe | `main` と組み立て。Scene から RenderPipeline への受け渡し（のちに FR-ECS-04 のシステム） | EditorLink、Scene、RenderPipeline |
| Editor.Core | ViewModel、コマンド、Undo、メッセージ | なし（画面に依存しない） |
| Editor.exe | WPF の画面 | Editor.Core |
| Tests | 対応する層のテスト | 対応する層 |

- **Scene とは何か:** 1 つのシーンの実行時の中身。シーンは、`.scene` に Unity と同じ YAML で保存する単位（FR-EDT-09、D-ENG-59）。Unity と違い、複数シーンの同時編集と Prefab は持たない（D-SCOPE-10）。ゲームロジックのスクリプトは、スクリプトの DLL に置く（D-SCOPE-17、FR-SCR-02）。
- **ECS:** コンポーネントは、データだけ。処理は、システムが持つ（D-ECS-05）。エディタでは Unity と同じ名前のコンポーネントとして見える（D-CNV-06）。
- **Asset を Scene から分ける理由:** RenderPipeline は、シェーダ、テクスチャ、メッシュを読み込む。そのときに、Scene を参照せずに済むようにするため。Scene は、アセットを GUID で参照する。
- **RenderPipeline は Scene を参照しない。** 計画書 §3.1 の「Scene から RenderScene のスナップショットを取り出す」の形にする。Runtime.exe が両方をつなぐ。
- **上向きの参照は作らない。** 作ったらビルドエラーにする（プロジェクト参照を書かない）。
- Editor と Runtime はプロジェクトとして参照しない。別プロセスで、TCP/IP のメッセージだけでつなぐ（D-EDT-05）。

## 4. ビルドの設定

**C++（`Directory.Build.props`）**

- C++23（`/std:c++23`。D-ENG-32）、`/permissive-`、`/utf-8`、`/W4`、`/MP`（並列コンパイル）
- 警告をエラーにするか（`/WX`）は未決。L0 の基準（警告を含めるか）と合わせて決める
- 層ごとに**プリコンパイルヘッダ**（`pch.h`）を持つ。`d3d12.h` と標準ライブラリはここに集める
- **ヘッダの規律:** `d3d12.h` を include するヘッダは RenderHardwareInterface の内側に閉じ込める。公開ヘッダは前方宣言を使う
- Unity ビルド（複数の .cpp をまとめる方式）は使わない。必要になってから測って入れる
- 出力先は `Build/bin/`（exe と `SDEngine.dll`）、`Build/lib/`（静的ライブラリと `SDEngine.lib`）、`Build/tests/`（テスト）。スクリプトの DLL は、ゲームのプロジェクトの `Library/ScriptAssemblies/` に出す（FR-SCR-05）。テスト用のアセンブリ（asmdef の `testAssembly` が真）の DLL は、`Library/TestAssemblies/` に出す（FR-AID-01）。設定は `Cpp.Common.props`（C++）と `Directory.Build.props`（C#）

**C#（`Directory.Build.props`、`Directory.Packages.props`）**

- `net10.0`（Editor は `net10.0-windows`）、`Nullable` 有効、`TreatWarningsAsErrors`
- NuGet の版は `Directory.Packages.props` に集める（中央管理）

**C++ の NuGet（`Cpp.Packages.props`、`packages.config`）**

利用ライブラリの一覧と版、足し方は [rules/libraries.md](libraries.md)。

- DirectX 系（Agility SDK、DXC、DirectXTex、WinPixEventRuntime）は、`packages.config` で入れる。`.vcxproj` が、`PackageReference` に正式には対応していないため。
- `packages.config` は exe のプロジェクト（`Runtime/Runtime/`、`Tests/Runtime.Tests/`）に置く。版は、`Cpp.Packages.props` にも書く。そのため、版を変えるときは、3 か所を合わせる。
- 復元は、Visual Studio ではビルドの前に自動で行われる。コマンドラインでは `Tests\RunTests.bat` が最初に行う（`msbuild -t:Restore -p:RestorePackagesConfig=true`）。
- git submodule のライブラリは、ヘッダの場所を `Cpp.Common.props` に足してある。`.cpp` を持つものは、D3D12 Memory Allocator、meshoptimizer、Dear ImGui、ImGuizmo。これらのビルドは、使う機能を作るときに足す。

## 5. ビルドの呼び出し

| 対象 | コマンド | 注意 |
|---|---|---|
| まとめてビルドとテスト | `Tests\RunTests.bat [Debug または Release]` | 内部でプロジェクトごとにビルドする。結果は `Build/test-results.txt` |
| よく使うコマンドの入口 | `Tools/sd.ps1 <build または test または editor または runtime または docs または check> [Debug または Release]` | PowerShell から実行する。Developer PowerShell でなくてもよい。中では、下の各コマンドを呼ぶ。`Tools/sd.ps1 help` で一覧が出る。`build -Project <プロジェクト名>` で、1 つのプロジェクトだけをビルドする。`build -Quiet` で、ソリューション全体をビルドする。どちらも、error と warning の行と、結果の 1 行だけを出す |
| ビルドしてエディタを起動 | `Tools\RunEditor.bat [Debug または Release] [nobuild]` | NuGet の復元、Runtime.exe と Editor.exe のビルドのあと、Editor.exe を起動する。テストは実行しない。`nobuild` を付けると、ビルドせずに起動する |
| C++ のプロジェクト | `msbuild <.vcxproj> -p:Configuration=Debug -p:Platform=ARM64`（`vcvarsarm64.bat` のあと。D-ENV-17） | |
| x64（C++ と C#） | `msbuild <.vcxproj> -p:Configuration=Debug -p:Platform=x64`（`vcvarsarm64_amd64.bat` のあと）、`dotnet build <.csproj> -p:Platform=x64` | 出力は `Build/x64/`。まとめては `Tools/sd.ps1 build -Platform x64`（D-ENV-17）。今はビルドしない（D-ENV-19。構成は残す） |
| C# のプロジェクト | `dotnet build <.csproj> -c Debug` | `dotnet build` は `.vcxproj` をビルドできない。ソリューション全体には使わない |
| MarkdownViewer（Rust） | `Tools/MarkdownViewer/` で `cargo build`（対象は `aarch64-pc-windows-msvc` だけ。x64 は作らない。D-ENV-17） | `cargo` は rustup で入れる（[開発環境.md](../../work/開発環境.md) の §3）。`RunTests.bat` の L0 と L1 が実行する |
| ソリューション全体 | `msbuild SDEngine.slnx -p:Configuration=Debug -p:Platform=ARM64` | Visual Studio の「.NET デスクトップ開発」ワークロードが要る。無いと、C# の SDK を解決できない |

- **RunTests.bat はソリューション全体ではなくプロジェクトごとにビルドする。** Visual Studio のワークロードに依存せず、AI が確実にビルドできるようにするため。
- 全体のビルドと Visual Studio での編集には、ワークロードが要る（入れ方は [開発環境.md](../../work/開発環境.md) の §3）。

## 6. IDE

- **Visual Studio 2026 Community（18.12.1）** を使う。C++ と C# の両方をこの IDE で扱う。
- `.slnx`（XML 形式のソリューション）は Visual Studio 2026 が標準で扱う。C++ のプロジェクトは `msbuild SDEngine.slnx` で読めることを確かめた（C# は上のワークロードが要る）。
- 2 プロセス（Editor.exe と Runtime.exe）は、複数のスタートアッププロジェクトで同時にデバッグする。

## 7. 作ったあとの確認

結果は 2026-11-20 のもの。1 は、2026-11-21 に確かめ直した。

| # | 確認 | 結果 |
|---|---|---|
| 1 | `msbuild SDEngine.slnx` が通る | 通る（2026-11-21。C++ と C# の両方。Debug で確かめた。`-restore -p:RestorePackagesConfig=true` を付けて、NuGet の復元も行う） |
| 2 | C# を `dotnet build` で通す（Editor.Core、Editor、Editor.Tests） | 通る |
| 3 | Visual Studio でソリューションが開け、Runtime と Editor を同時に起動できる | **未確認**（ワークロードは導入済み。人間が Visual Studio で確かめる） |
| 4 | `Tests\RunTests.bat` が、doctest と xUnit のテストを実行して通る（Debug と Release） | 通る。わざと壊すと、C++ と C# の両方が FAIL になり、終了コードが 1 になることも確かめた |

## 8. 未確定

| 論点 | 今の案 |
|---|---|
| C++ の PlatformToolset | v145（Visual Studio 2026）。確認済み |
| 警告をエラーにするか | L0 の基準と合わせて決める |
| 1 つの doctest exe か、ライブラリごとの exe か | 1 つ（プロジェクトが増えない）。リンクが遅くなったら分ける |
