# ビルドとテスト

- まとめて実行: `Tests\RunTests.bat [Debug|Release]`。L0（ビルド）と L1（単体テスト）を実行する。L2（画像テスト）は、ヘッドレスの画像テストができるまで SKIP と表示される。2 つ目の引数 `Tests\RunTests.bat Debug "<フィルタ>"` で、L2 UI automation を `dotnet test --filter` で絞れる（例: `FullyQualifiedName~Layout`）。`none` なら UI 自動化を動かさず SKIP と表示する（D-PH-33）。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。C++ のビルドの時間も結果の行に出る（D-ENG-36。`Build/` を消していなければ差分ビルドの時間）。
- C++ のビルドのログに自分のコードの警告（`warning C`、`warning LNK`）が 1 つでもあれば、L0 を FAIL にする（D-ENG-44）。差分ビルドでは、そのときコンパイルしたファイルだけを見る。
- 完了を宣言する前に、`RunTests.bat` の結果を出す。実行していないものは「未検証」と書く。
- ビルドの対象は Arm64 だけ（D-ENV-14）。C++ は `vcvarsarm64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=ARM64`。C# は `dotnet build <.csproj>`。`dotnet build` は `.vcxproj` をビルドできない。
- 検証の失敗を、テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で解決しない（`docs/development-rules.md` §2.2）。

## 出力を絞る（D-PH-30）

読んだ出力は会話に残り、以降のターンで毎回入力し直されるため、要る行だけを読む。

- `RunTests.bat` の画面の出力は捨てる（`cmd /c Tests\RunTests.bat Debug > NUL 2>&1`）。結果は `Build/test-results.txt` を読む。
- `Build/test-log.txt` は全文を読まない。失敗の行と前後だけを出す（例: `rg -n -C 3 -m 20 "error|FAIL|failed|Exception" Build/test-log.txt`）。
- 大きなファイル（ログ、NuGet のパッケージの XML や生成物、長いソース）は、`rg` で探してから、要る範囲だけを読む。同じファイルの全文を読み直さない。
- `git diff` は、`--stat` で大きさを見てから、ファイルを絞って出す。
- ビルドだけを確かめるときは、`Tools/sd.ps1 build -Project <プロジェクト名>`（または全体の `-Quiet`）を使う。error と warning の行と、結果の 1 行だけを出す。

## 整形と clangd

- 変更した C++ のファイルの整形: `pwsh -NoProfile -File Tools/Format-Changed.ps1`（`-Check` で書き換えずに確かめる。整形の要るファイルがあれば終了コード 1）。
- clangd 用の `compile_commands.json`（Git に入れない）: `pwsh -NoProfile -File Tools/Gen-CompileCommands.ps1`。`.vcxproj` を変えたら作り直す。clangd の設定は `.clangd`。警告の基準は MSVC のビルドで、clangd の警告は L0 の判定に使わない。

進め方（実装、動作検証、レビューの順とセッションの分担）は [docs/development-rules.md](../development-rules.md)。
