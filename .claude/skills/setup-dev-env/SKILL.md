---
name: setup-dev-env
description: SDEngine（DX12 と C++20 のエンジン、WPF のエディタ）を作る Windows 機の開発環境を確認し、足りないものを入れる。「環境構築」「開発環境を確認」「MSVC を入れて」と言われたときに使う。
disable-model-invocation: true
---

# 開発環境のセットアップ

仕様は `docs/草案/05_dev_environment.md`。このスキルはその確認（§5）と導入（§2）を自動にしたもの。

## 手順

1. **確認する（読み取りだけ。環境は変わらない）。**
   `pwsh -NoProfile -File .claude/skills/setup-dev-env/check.ps1`
   表で `OK` / `MISSING` / `CHECK` / `INFO` が出る。終了コードは、必須項目が `MISSING` なら 1、全部そろっていれば 0。
2. **不足があれば、何を入れるかをユーザーに伝えて、承認を得る。** 承認なしで入れない。インストールはシステムを変更する。
3. **承認された項目だけ入れる。**
   `pwsh -NoProfile -File .claude/skills/setup-dev-env/install.ps1 -Item <msvc|vs-dotnet|rules-link|rider|pix|graphics-tools>`
   - `-Execute` を付けないと、実行する内容を表示するだけ（ドライラン）。まずドライランを見せ、承認後に `-Execute` を付けて実行する。
   - **管理者権限が要る項目（`msvc`、`vs-dotnet`、`graphics-tools`）**: 今のシェルが管理者でなければ、スクリプトは実行せず「管理者の PowerShell で次の 1 行を実行してください」と出して終了する（終了コード 2）。その行をユーザーに渡し、実行後にもう一度確認に戻る。UAC やインストーラを勝手に回避しない。
   - GPU ドライバの更新、Rider のサインインは人間の操作。スクリプトは扱わない。
4. **もう一度確認する。** 全部 `OK` になるまで繰り返す。
5. **記録する。** 入れた版と日付を `docs/草案/05_dev_environment.md` の §6 に書く。

## 範囲外

- DXR 1.1 と Agility SDK の版は、D3D12 の初期化（FR-RHI-01）のプログラムができるまで確かめられない（05 の §5 の 8、9）。
- NuGet と git submodule の導入と `.sln` の作成は、リポジトリの土台を作るタスク（05 の E-7）で行う。

## 注意

- スクリプトは PowerShell 7（`pwsh`）で動かす。Windows PowerShell 5.1 では日本語が文字化けする。
- `cl` と `msbuild` は通常のシェルの PATH に出ない。C++ をビルドするときは `vcvars64.bat` を呼ぶか、開発者用 PowerShell を使う（`check.ps1` は `vswhere` で場所を探す）。
