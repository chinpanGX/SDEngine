# NFR-13 算術の整理

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書（41_非機能 §2）、決定記録（D-PH-57、D-PH-41、D-PH-50、D-PH-54、D-PH-55、D-ENG-44、D-ENG-58）、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。行の番号は 2026-11-26 の `main`（1c5972f）のもの。着手するときに、検査のスクリプトで探し直す。

## 要件

`Float3` の演算（足し算、引き算、定数倍、内積、長さ、正規化）を `Runtime/Core/Math.h` の自由関数にまとめ、各ライブラリの `.cpp` にあるローカルな定義の重複をなくす。`Float3` から `Vector3`（`Core/Reflection/ValueTypes.h`）への変換も 1 か所にまとめる。公開ヘッダーの `DirectX::XMFLOAT4X4` は変えない。動きは変えない。

## 受け入れ条件（仕様書のまま）

1. `Runtime/Core/Math.h` に `Float3` の `Add`、`Subtract`、`Scale`、`Dot`、`Length`、`Normalize` がある。`Normalize` は、長さが呼び出し側の渡したしきい値以下のときに、呼び出し側が渡した値を返す。L1 の単体テスト（`Runtime.Tests` の `MathTests`）で確かめる。
2. `Runtime/Core/Math.h`、`Math.cpp` のほかに、`Runtime/` に `Float3` の `Add`、`Subtract`、`Scale`、`Dot`、`Length`、`Normalize`、`Normalized` の定義が 0 件で、`ToVector3(const Float3&)` の定義は `Runtime/` に 1 つだけ。L1 の検査（`Tests/Check-LocalMath.ps1`）で確かめる。
3. まとめる前と動きが同じ: `Runtime.Tests` が failed 0 で終わり、`Tests/` の golden、期待値、許容値を書き換えない。

## 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Runtime/Core/Math.h/.cpp` | `Add`、`Subtract`、`Scale`、`Dot`、`Length`、`Normalize` | 変える。`[[nodiscard]] … noexcept` の自由関数を宣言し、定義は `Math.cpp` に置く。`std::sqrt` は `Math.cpp` で使うので、ヘッダーに `<cmath>` を足さない |
| Core | `Runtime/Core/Reflection/ValueTypes.h` | `ToVector3(const Float3&)` | 変える。`[[nodiscard]] inline Vector3 ToVector3(const Float3& value) noexcept` を足す。`#include "Core/Math.h"` を足す |
| Asset | `Runtime/Asset/BuiltinPrimitives.cpp` | — | 変える。ローカルな `Scale`（41 行）、`Add`（46 行）を消す |
| EditorLink | `Runtime/EditorLink/GizmoController.cpp` | — | 変える。ローカルな `Add`（74 行）、`Subtract`（78 行）、`Scale`（82 行）、`Dot`（86 行）、`Length`（90 行）、`Normalized`（94 行）を消す。`ToVector3(DirectX::FXMVECTOR)`（195 行）は別のオーバーロードなので残す |
| EditorLink | `Runtime/EditorLink/SceneCameraController.cpp` | — | 変える。ローカルな `Add`（38 行）、`Scale`（43 行）を消す |
| EditorLink | `Runtime/EditorLink/ViewCameraService.cpp` | — | 変える。ローカルな `ToVector3(const Float3&)`（11 行）を消す |
| RenderPipeline | `Runtime/RenderPipeline/Shadows/CascadedShadowMap.cpp` | — | 変える。ローカルな `Normalize`（12 行）を消す |
| RenderPipeline | `Runtime/RenderPipeline/Volume/VolumeManager.cpp` | — | 変える。ローカルな `Subtract`（23 行）、`Dot`（28 行）、`Length`（33 行）を消す |
| RenderPipeline | `Runtime/RenderPipeline/SunState.cpp` | — | 変える。ローカルな `Length`（11 行）を消す。このファイルは 2026-11-26 の時点で `impl/08` だけに在り、08 をマージすると `main` に入る |
| RenderPipeline | `Runtime/RenderPipeline/Debug/VolumeDebugPanel.cpp` | — | 変える。ローカルな `ToVector3(const Float3&)`（122 行）を消す |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp` | — | 変える。ローカルな `Normalized(float x, float y, float z)`（53 行。65 行と 169 行で使う）を消す |
| Tests | `Tests/Runtime.Tests/Core/MathTests.cpp` | テストケース 2 つ | 足す |
| Tests | `Tests/Check-LocalMath.ps1` | — | 新しく作る。ローカルな定義が残っていないかを調べる |
| Tests | `Tests/RunTests.bat` | — | L1 の行を足す |

- 新しい型や演算子のオーバーロードは作らない。自由関数だけを足す。
- ローカルな定義を消すのと、共通の関数を呼ぶように変えるのは、同じライブラリの同じ変更で行う。両方が見えると、呼び出しがあいまいになってビルドが通らない。
- `Scale` などの名前が、`SDEngine` 名前空間の既存の名前とぶつからないかを、ライブラリごとのビルドで確かめる。
- 公開ヘッダーの `DirectX::XMFLOAT4X4` は変えない。

## この作業の計画で決めたこと（D-PH-41）

- 正規化の宣言は `[[nodiscard]] Float3 Normalize(const Float3& value, const Float3& fallback, float epsilon = 0.0f) noexcept;` にする。長さが `epsilon` 以下なら `fallback` を返す。それ以外は各成分を長さで割る。今の 3 つの定義のうち 2 つが割り算で、それに合わせる。
- 呼び出し側は、しきい値と `fallback` を今のまま渡す。
  - ギズモ（`GizmoController.cpp`）: `1e-12f` と `{0, 0, 0}`。
  - `RenderExtractSystem.cpp`: 既定の `0.0f` と `{0, 0, 1}`。3 つの `float` から `Float3` を作って渡す。
  - `CascadedShadowMap.cpp`: 今の条件は `length < 1e-8f`（等しいときは割る）なので、`std::nextafter(1e-8f, 0.0f)` と `{0, 1, 0}` を渡す。理由を 1 行のコメントに書く（D-ENG-58）。
- `Length` は `std::sqrt(Dot(value, value))` にする。今の式と演算の順が同じ。
- `ToVector3(const Float3&)` は `Core/Reflection/ValueTypes.h` に 1 つだけ置く。`Vector3` の定義がそこにあり、`Core/Math.h` は `<cstdint>` だけを include する軽いヘッダーのままにするため。

## 手順

1. 着手の条件を確かめる。`impl/09` に、08 をマージした `main` が入っていること（`Runtime/RenderPipeline/SunState.cpp` が在ること）。無ければ `main` を取り込む。08 がまだ `main` にマージされていなければ、この要件を保留にして報告する。
2. まとめる前に、`Build\tests\Debug\Runtime.Tests.exe` が failed 0 で終わることを確かめる。落ちていたら、止めて報告する。
3. 検査を先に作る。`Tests/Check-LocalMath.ps1` と `Tests/RunTests.bat` の行を足し、検査が FAIL になることを確かめる。出た一覧が、上の表の演算 16 件と `ToVector3(const Float3&)` 2 件をすべて挙げていることを確かめる。
4. `MathTests.cpp` にテストを足し、ビルドエラーで失敗することを確かめる。そのあと `Math.h`、`Math.cpp` に関数を足す。
5. ライブラリごとに置き換える。順は Core、Asset、RenderPipeline、EditorLink、Runtime.exe。1 つずつ `pwsh -NoProfile -File Tools/sd.ps1 build -Project <名前>` でビルドし、関係するテストを回す。
6. `ToVector3(const Float3&)` を `ValueTypes.h` にまとめ、`ViewCameraService.cpp` と `VolumeDebugPanel.cpp` のローカルな定義を消す。
7. 検査が PASS になることを確かめ、`pwsh -NoProfile -File Tools/Format-Changed.ps1` で整形する。

## テストコード

`Tests/Runtime.Tests/Core/MathTests.cpp` に足す（`-tc="Float3*"` で絞れる）。

```cpp
TEST_CASE("Float3 Add, Subtract, Scale, Dot and Length follow the component formulas")
{
    const SDEngine::Float3 a{1.0f, 2.0f, 3.0f};
    const SDEngine::Float3 b{4.0f, -5.0f, 6.0f};
    CHECK(SDEngine::Add(a, b) == SDEngine::Float3{5.0f, -3.0f, 9.0f});
    CHECK(SDEngine::Subtract(a, b) == SDEngine::Float3{-3.0f, 7.0f, -3.0f});
    CHECK(SDEngine::Scale(a, 2.0f) == SDEngine::Float3{2.0f, 4.0f, 6.0f});
    CHECK(SDEngine::Dot(a, b) == 12.0f);
    CHECK(SDEngine::Length(SDEngine::Float3{3.0f, 4.0f, 0.0f}) == 5.0f);
}

TEST_CASE("Float3 Normalize divides by the length, and returns the fallback at or below epsilon")
{
    const SDEngine::Float3 fallback{0.0f, 1.0f, 0.0f};
    CHECK(SDEngine::Normalize(SDEngine::Float3{0.0f, 0.0f, 2.0f}, fallback) == SDEngine::Float3{0.0f, 0.0f, 1.0f});
    CHECK(SDEngine::Normalize(SDEngine::Float3{0.0f, 0.0f, 0.0f}, fallback) == fallback);
    CHECK(SDEngine::Normalize(SDEngine::Float3{0.5f, 0.0f, 0.0f}, fallback, 0.5f) == fallback);
    CHECK(SDEngine::Normalize(SDEngine::Float3{1.0f, 0.0f, 0.0f}, fallback, 0.5f) == SDEngine::Float3{1.0f, 0.0f, 0.0f});
}
```

`Float3` に `==` が無ければ、成分ごとの `CHECK` に書き直す（演算子は足さない）。

`Tests/Check-LocalMath.ps1`（ASCII。形は `Tests/Check-SourceSize.ps1` に合わせる: `param([string]$Root = (Split-Path -Parent $PSScriptRoot))`、`$ErrorActionPreference = 'Stop'`、見つけた行を `[ERROR]` で出して終了コード 1、無ければ `[OK]` の 1 行で終了コード 0）。

- 調べるファイル: `Runtime/` の下の `.h` と `.cpp`（`Get-ChildItem -LiteralPath $runtime -Recurse -File | Where-Object { $_.Extension -in '.h', '.cpp' }`）。`Runtime/Core/Math.h` と `Runtime/Core/Math.cpp` は除く。
- 大文字と小文字を区別する（`Select-String -CaseSensitive`）。
- 演算の定義（0 件であること）: `^\s*(\[\[nodiscard\]\]\s+)?((static|inline|constexpr)\s+)*(Float3|float)\s+(Add|Subtract|Scale|Dot|Length|Normalize|Normalized)\s*\(`
- `ToVector3` の定義（`Runtime/` 全体でちょうど 1 件であること）: `^\s*(\[\[nodiscard\]\]\s+)?((static|inline|constexpr)\s+)*Vector3\s+ToVector3\s*\(\s*const\s+Float3\s*&`
- 限界: 戻り値の型と関数名が別の行にある定義は見つけない。整形の規約（`.clang-format`）では 1 行に収まるので、この形で足りる。

`Tests/RunTests.bat` に足す行（ASCII。L1 のほかの検査の行の並びに置く）。

```bat
rem Float3 operations are defined only in Runtime/Core/Math (NFR-13).
>> "%LOG%" echo ===== L1 local math =====
pwsh -NoProfile -File "%ROOT%\Tests\Check-LocalMath.ps1" > "%BUILD%\local-math.txt" 2>&1
call :record "L1 local math (Float3 operations)"
type "%BUILD%\local-math.txt" >> "%LOG%"
```

## 動作検証

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Runtime.Tests` のあと、`Build\tests\Debug\Runtime.Tests.exe -tc="Float3*"` | doctest の結果の行（failed 0） |
| 2 | `pwsh -NoProfile -File Tests/Check-LocalMath.ps1` が終了コード 0 | `[OK]` の行 |
| 3 | `Build\tests\Debug\Runtime.Tests.exe`（絞り込みなし）が failed 0。`git diff --stat <着手の前のコミット> -- Tests/` に出るのが `MathTests.cpp`、`Check-LocalMath.ps1`、`RunTests.bat` だけ。`pwsh -NoProfile -File Tools/sd.ps1 build -Project Runtime` も通る | doctest の結果の行、`git diff --stat` の出力、ビルドの結果の行 |

要件ごとの動作検証なので、全体の `RunTests.bat` と Release は回さない（D-PH-50）。画像は `/run-plan` 中は比べない（D-PH-54）。候補画像は実装完了後に Codex が判定する（D-PH-55）。

## 実装で確かめること

- 置き換える前に、各ローカルな定義の本体を読み、共通の式と演算の順が同じかを確かめる。この作業の計画を書いた時点で本体を読んだのは `GizmoController.cpp`、`CascadedShadowMap.cpp`、`RenderExtractSystem.cpp` だけで、`BuiltinPrimitives.cpp`、`SceneCameraController.cpp`、`VolumeManager.cpp`、`SunState.cpp` は読んでいない。違っていたら、呼び出し側で元の意味を保ち、報告する。
- ギズモの正規化は、今は逆数を掛けている（`Scale(a, 1.0f / length)`）。共通の `Normalize` は割り算なので、最後の 1 ビットが変わりうる。`GizmoControllerTests` が、期待値と許容値を書き換えずに通ることを確かめる。落ちたら、テストを書き換えず、ギズモの呼び出し側だけ `Scale(v, 1.0f / Length(v))` の形で元の式を保ち、報告する。
- 自分のコードの警告が 1 つでもあれば L0 が FAIL になる（D-ENG-44）。使われなくなった include（`<cmath>` など）は、そのファイルでまだ使っているかを見てから消す。

## 作る順番の注意

- Game View（FR-GV-01）の後に作る。`RenderExtractSystem.cpp` を同じブランチ（`impl/09`）で続けて変えるため（D-PH-57）。
- `GizmoController` の分割（NFR-14）の前に作る。先に `GizmoController.cpp` のローカルな演算を消しておくと、分割で移すコードが減る。
- `RenderExtractSystem.cpp` と `VolumeDebugPanel.cpp` は、13 の FR-LGT-03 も変える。09 を `main` にマージしてから作る。

## 先に要るもの

- Game View（FR-GV-01）。`RenderExtractSystem.cpp` を先に変える。
- 太陽の向きへの空・影・環境光の追従（FR-TOD-03。08）。`SunState.cpp` が `main` に入る。
- RunTests.bat による一括検証（NFR-06）。L1 の行の形と `:record` を使う。

## 確認したいこと

なし（D-PH-57 と、この作業の計画で決めた。D-PH-41）。
