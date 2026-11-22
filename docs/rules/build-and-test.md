# ビルドとテスト

- まとめて実行: `Tests\RunTests.bat [Debug|Release]`。L0（ビルド）と L1（単体テスト）を実行する。L2（画像テスト）は、ヘッドレスの画像テストができるまで SKIP と表示される。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。C++ のビルドの時間も結果の行に出る（D-ENG-36。`Build/` を消していなければ差分ビルドの時間）。
- C++ のビルドのログに自分のコードの警告（`warning C`、`warning LNK`）が 1 つでもあれば、L0 を FAIL にする（D-ENG-44）。差分ビルドでは、そのときコンパイルしたファイルだけを見る。
- 完了を宣言する前に、`RunTests.bat` の結果を出す。実行していないものは「未検証」と書く。
- ビルドの対象は Arm64 だけ（D-ENV-14）。C++ は `vcvarsarm64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=ARM64`。C# は `dotnet build <.csproj>`。`dotnet build` は `.vcxproj` をビルドできない。
- 検証の失敗を、テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で解決しない（`docs/development-rules.md` §2.2）。

進め方（実装、動作検証、レビューの順とセッションの分担）は [docs/development-rules.md](../development-rules.md)。
