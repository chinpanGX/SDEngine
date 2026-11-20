# 開発環境

| 項目 | 内容 |
|---|---|
| 版 | v0.1 案（2026-11-20） |
| 対象 | DX12 エンジン（C++20）と Unity 風エディタ（WPF、C#）を作る Windows 機 |
| 使い方 | 上から順に環境を作る。各ステップの「確認」のコマンドが通れば、そのステップは完了。全部通ったら M0（画面クリアと三角形）に着手できる |
| 関連 | [03_decisions.md](03_decisions.md) の D-ENV、D-ENG-02、D-ENG-05。[04_open_issues.md](04_open_issues.md) の Q-EDT-05〜08、R-10、R-11 |

## 0. 読み方

- **[人]** と付いたステップは、人間が実行する（管理者権限、インストーラの操作、サインインが要るため）。付いていないものは AI が実行してよい。
- 版の数字は、2026-11-20 時点の草案の値。実際に入れた版は §6 の記録欄に書く。
- 「現状」は 2026-11-20 にこの PC で確かめた結果。変更はしていない。
- 自動化: このファイルの確認と導入は `.claude/skills/setup-dev-env/`（`check.ps1`、`install.ps1`）で実行できる。

## 1. 現状と不足

| 項目 | 必要なもの | 現状（2026-11-20） | 状態 |
|---|---|---|---|
| OS | Windows 11 | Windows 11 Home（10.0.26300） | 済 |
| GPU | DXR Tier 1.1 対応 | NVIDIA GeForce RTX 3060 Ti（ドライバ 32.0.16.1088）。DXR 1.1 の対応は M0 のログで確かめる（§5） | 済（M0 で確認） |
| .NET SDK | .NET 10 | 10.0.401（7.0.400 も入っている） | 済 |
| Windows SDK | 10.0.26100 以降 | 10.0.26100.0 | 済 |
| git | 必要 | 2.46.1 | 済 |
| CMake | 補助（DXC などのツール用）。必須ではない | 入っている | 済 |
| Visual Studio（MSVC を含む） | C++ のビルド（`cl`、`msbuild`、`.vcxproj`）と IDE（D-ENV-02） | Visual Studio 2026 Community（18.12.1）が `C:\Program Files\Microsoft Visual Studio\18\Community` にある。`cl` と `msbuild` は通常のシェルの PATH には出ない（開発者用 PowerShell か `vcvars64.bat` が要る） | 済 |
| Rider | 使わない（D-ENV-02 を 11-20 に変更） | 2026.2.3.1 が入っているが、このプロジェクトでは使わない | 不要 |
| Graphics Tools（Windows の機能） | D3D12 の Debug Layer（NFR-02） | `d3d12sdklayers.dll` がある | 済 |
| PIX | パスの確認（FR-RG-05、FR-DBG-08） | 2611.19 を導入（2026-11-21） | 済 |
| DXC、Agility SDK、各ライブラリ | NuGet と git submodule で入れる | 導入済み（2026-11-21。版は §6） | 済 |

## 2. 環境の作り方

### E-1. [人] GPU ドライバを更新する

- 目的: DXR 1.1 と最新の Agility SDK を使うため。
- 手順: NVIDIA の公式サイトか NVIDIA app から、最新の Game Ready / Studio ドライバを入れる。
- 確認: `nvidia-smi` が通り、ドライバの版が出る。

### E-2. [人] Visual Studio の C++ ワークロードを確かめる

- 目的: `.vcxproj` と C++20 をビルドし、IDE として使う（D-ENV-02）。Visual Studio 2026 は入っている。Build Tools の別導入は不要。
- 手順:
  1. Visual Studio Installer で、ワークロード **「C++ によるデスクトップ開発」（`Microsoft.VisualStudio.Workload.NativeDesktop`）** と **「.NET デスクトップ開発」（`Microsoft.VisualStudio.Workload.ManagedDesktop`、WPF 用）** が入っていることを確かめる。
  2. 個別のコンポーネントで、次が入っていることを確かめる: MSVC の最新の x64/x86 ビルドツール、Windows 11 SDK（10.0.26100 以降）、C++ CMake tools、C++ AddressSanitizer（任意）。
- 確認（開発者用 PowerShell、または `vcvars64.bat` を呼んだあと）:
  - `cl` を実行して、コンパイラの版が出る。
  - `msbuild -version` が通る。
- 注意: 通常の PowerShell には `cl` と `msbuild` が出ない。AI がビルドするときは、先に `vcvars64.bat` を呼ぶか、開発者用 PowerShell を使う。この呼び方は、プロジェクト作成時に `Tests/` のスクリプトへ書く（Q-TST-01）。

### E-3. [人] Windows の Graphics Tools を入れる

- 目的: D3D12 の Debug Layer を使う。入っていないと、M0 の「Debug Layer のエラー 0」（FR-RHI-01）を確かめられない。
- 手順: 設定 > システム > オプション機能 > 機能を表示 > 「Graphics Tools」を追加する。
- 確認: M0 で `D3D12GetDebugInterface` が成功する。それまでは、オプション機能の一覧に「Graphics Tools」があることを見る。

### E-4. Visual Studio で 2 プロセスをデバッグできるようにする

- 目的: エディタ（C#）とランタイム（C++）を別プロセスのままデバッグする（D-ENV-03）。
- 手順: ソリューションを開いたら、ソリューションのプロパティ > スタートアッププロジェクト > 「複数のスタートアッププロジェクト」で、Editor と Runtime の両方を「開始」にする。
- 確認: F5 で Editor.exe と Runtime.exe が両方起動し、それぞれにブレークポイントで止まる（プロジェクト作成後に確かめる）。

### E-5. [人] .NET 10 SDK を確かめる（入れ直しは不要）

- 目的: エディタ（WPF）を作る（Q-EDT-05）。
- 確認: `dotnet --list-sdks` に `10.0.` で始まる行がある。`dotnet new wpf` が通る（プロジェクト作成時に確かめる）。
- 注意: 7.0.400 の SDK が同居している。`global.json` で 10.x に固定する（§4）。

### E-6. PIX を入れる（任意）

- 目的: GPU のキャプチャでパス名と時間を見る（FR-RG-05）。
- 手順: Microsoft の公式サイトから PIX for Windows を入れる。
- 確認: PIX が起動する。M3 までに入れる。

### E-7. リポジトリの土台を作る

プロジェクト作成の最初のタスク（M0 の前）として AI が行う。

- `.gitignore`（`bin/`、`obj/`、`.vs/`、`.idea/` など）
- `Runtime/`（C++、`.vcxproj`）、`Editor/`（C#、`.csproj`）、`Tests/`、`docs/`
- 1 つのソリューション（`SDEngine.slnx`。Q-EDT-08）。Runtime.exe と Editor.exe は同じ出力フォルダに作る。構成は [../project-structure.md](../project-structure.md)
- `global.json`（.NET 10 に固定）
- NuGet と git submodule の導入（§3）
- `Tests/RunTests.bat`（FR-TST-01）の骨組み
- 確認: ソリューションが Visual Studio で開け、`msbuild` が通る。C# の `Editor.Core` は `dotnet build` でも通る（`dotnet build` は `.vcxproj` をビルドできないので、ソリューション全体には使わない）

## 3. ライブラリ

D-ENV-05 に従う: DirectX 系は NuGet、それ以外は git submodule。版は導入時に最新の安定版を確かめ、§6 に記録する。

| 種類 | ライブラリ | 備考 |
|---|---|---|
| NuGet（DirectX 系） | Agility SDK（1.620.x。D-ENG-02） | `D3D12SDKVersion = 620` と `D3D12SDKPath` を export。配置ミスは R-11 |
| | DXC（DirectX Shader Compiler） | ライブラリとして組み込む（D-ENG-03） |
| | DirectXTex | DDS / PNG の読み込み |
| | WinPixEventRuntime | PIX のマーカー |
| NuGet（C#） | CommunityToolkit.Mvvm、AvalonDock（v5）とその MVVM 連携、xUnit | Q-EDT-06、Q-EDT-07、D-EDT-07 |
| git submodule | D3D12 Memory Allocator、EnTT、cgltf、meshoptimizer、nlohmann/json、doctest、Dear ImGui（docking）、ImGuizmo | D-ENG-05、D-ENG-08 |
| ツール（導入しない） | OCIO | ACES 2.0 の LUT のベイクにだけ使う（D-ENG-07）。M5 で入れる |

## 4. 規約

- `global.json` で .NET 10 に固定する（7.0 が同居しているため）。
- 文字コードは UTF-8（BOM なし）。シェーダ（`.hlsl`）も同じ。
- ビルドの呼び出しは `Tests/` のスクリプトにまとめ、AI が環境変数に依存しないようにする（`vcvars64.bat` の呼び出しを含める）。
- 長いパスの問題が出たら、Windows の「長いパスを有効にする」と `git config core.longpaths true` を設定する。

## 5. 全体の確認

次が全部通れば、M0 に着手できる。

| # | 確認 | コマンド・見方 | 通る条件 |
|---|---|---|---|
| 1 | ドライバ | `nvidia-smi` | 版が出る |
| 2 | C++ ビルド | 開発者用 PowerShell で `cl`、`msbuild -version` | 版が出る |
| 3 | .NET | `dotnet --list-sdks` | `10.0.` の行がある |
| 4 | git | `git --version` | 版が出る |
| 5 | Visual Studio | `vswhere` の版（`check.ps1`） | 2026（18.x）で C++ ワークロードがある |
| 6 | Graphics Tools | オプション機能の一覧 | 「Graphics Tools」がある |
| 7 | 土台 | 空のソリューションを `msbuild` でビルド。`Editor.Core` を `dotnet build` でビルド | どちらも成功 |
| 8 | DXR 1.1 | M0 のプログラムが `D3D12_FEATURE_D3D12_OPTIONS5` で `RaytracingTier` を読み、ログに出す | `D3D12_RAYTRACING_TIER_1_1` 以上 |
| 9 | Agility SDK | M0 の起動ログ | 版 620 が出る（FR-RHI-01） |

8 と 9 は、M0 のプログラムができてから確かめる。

## 6. 導入の記録

開発環境（OS、ドライバ、Visual Studio、SDK、ツール）の版をここに書く。**ライブラリ（NuGet、git submodule）の版は、[rules/libraries.md](../rules/libraries.md) に書く**（2026-11-21 にそちらへ移した）。GPU やドライバを変えたら、画像テストの golden を作り直し、03_decisions.md の変更履歴にも記録する（NFR-03、D-TST-04）。

| 項目 | 版 | 日付 | メモ |
|---|---|---|---|
| GPU ドライバ | NVIDIA 610.88（`nvidia-smi` の表記。Windows の表記は 32.0.16.1088） | 2026-11-21 | 確認しただけで、更新はしていない |
| Visual Studio（MSVC を含む） | 2026 Community 18.12.1（確認済み） | 2026-11-20 | IDE も兼ねる（D-ENV-02）。Build Tools は使わない |
| Windows SDK | 10.0.26100.0（確認済み） | 2026-11-20 | |
| .NET SDK | 10.0.401（確認済み） | 2026-11-20 | |
| Rider | 使わない | 2026-11-20 | D-ENV-02 を Visual Studio に変更 |
| PIX | 2611.19 | 2026-11-21 | `install.ps1 -Item pix`（winget の `Microsoft.PIX`） |
| Visual Studio「.NET デスクトップ開発」ワークロード | 導入済み（確認済み） | 2026-11-21 | WPF を Visual Studio で開き、msbuild で C# をビルドするのに要る。`check.ps1` が OK で、`msbuild SDEngine.slnx` が C# も含めて通ることを確かめた |

## 7. 未確定

| ID | 論点 | 今の案 |
|---|---|---|
| Q-ENV-01 | Visual Studio の版 | 2026 Community 18.12.1 で確認済み |
| Q-ENV-02 | 2 プロセスの同時デバッグ | 複数のスタートアッププロジェクト（E-4）。プロジェクト作成後に確かめる |
| Q-ENV-03 | DXC を NuGet で入れるか、CMake で作るか | NuGet（D-ENV-05 と同じ） |
| Q-ENV-04 | CI（GitHub Actions など）を用意するか | 当面は作らない。RunTests.bat を手元で回す |
