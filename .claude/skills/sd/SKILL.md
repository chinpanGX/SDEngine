---
name: sd
description: SDEngine のよく使うコマンド（ビルド、テスト、エディタの起動、Runtime の実行、docs の検査）を Tools/sd.ps1 で実行する。「ビルドして」「テストを回して」「エディタを起動して」「Runtime を実行して」「docs を検査して」と言われたとき、または /sd build のように呼ばれたときに使う。
argument-hint: "<build|test|editor|runtime|docs> [Debug|Release] [-NoBuild] [-Project <name>] [-Quiet]"
---

# sd: よく使うコマンド

入口は `Tools/sd.ps1`。中身を書き換えるときは、このファイルの表も合わせる。

## 実行する

引数: `$ARGUMENTS`

1. 引数が空なら、下の表を見せる。そして、どれを実行するかを聞く（何も実行しない）。
2. 引数があれば、リポジトリの直下で次を実行する。引数はそのまま渡す。

   `pwsh -NoProfile -File Tools/sd.ps1 $ARGUMENTS`

3. 終了コードと、出力の要点を伝える。出力の要点は、成功か失敗か、失敗ならエラーの行。実行していないものを「通った」と書かない。

| コマンド | 動作 | 構成 |
|---|---|---|
| `build` | ソリューション全体をビルドする（NuGet の復元も行う）。`-Project <プロジェクト名>`（例: `Core`）で、1 つだけをビルドする。`-Quiet` で、全体をビルドする。どちらも、error と warning の行と、結果の 1 行だけを出す | `Debug`（既定）か `Release` |
| `test` | ビルドと単体テスト（`Tests/RunTests.bat`）。結果は `Build/test-results.txt`、全ログは `Build/test-log.txt` | 同上 |
| `editor` | Runtime.exe と Editor.exe をビルドして、エディタを起動する（`Tools/RunEditor.bat`）。`-NoBuild` でビルドを省く | 同上 |
| `runtime` | ビルド済みの Runtime.exe を実行する | 同上 |
| `docs` | `work/index.md` を更新して、docs を検査する | なし |

## 言葉で頼まれたとき

| 言われたこと | 実行するもの |
|---|---|
| 「ビルドして」 | `build` |
| 「テストして」「検証して」 | `test`（完了を宣言する前は、Debug と Release の両方） |
| 「エディタを起動して」「立ち上げて」 | `editor` |
| 「Runtime を実行して」 | `runtime`（無ければ先に `build`） |
| 「docs を検査して」 | `docs` |

## 注意

- **`editor` の前に、動いている Editor.exe を確かめる。** 動いていると、exe がロックされる。そのため、ビルドが失敗する。利用者が開いた窓を、聞かずに閉じない。
- **`test` が失敗したら、`Build/test-log.txt` のエラーの行を読んでから報告する。** テストの削除、skip、期待値の書き換えで通さない（`.claude/rules/build-and-test.md`）。
- `docs` は `work/index.md` を書き換える（生成物）。ほかのコマンドは、`Build/` と `packages/` の外を書き換えない。
