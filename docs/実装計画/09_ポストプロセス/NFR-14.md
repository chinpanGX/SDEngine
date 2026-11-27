# NFR-14 GizmoController の分割

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、決定記録（D-PH-57、D-PH-41、D-PH-50、D-ENG-35、D-ENG-37、D-ENG-44）、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。行の番号は 2026-11-26 の `main`（1c5972f）の `Runtime/EditorLink/GizmoController.cpp`（1007 行）。算術の整理（NFR-13）でローカルな演算（74〜98 行）が消えて番号がずれるので、着手するときに `rg -n` で関数の名前を探し直す。

要件: ギズモの制御（`Runtime/EditorLink/GizmoController.cpp`）を、役割（入力の受け取り、対象の収集とギズモの行列、ドラッグと送信、画面上の当たり判定）ごとのファイルに分ける。`GizmoController` の公開の関数と呼び出し側は変えない。動きは変えない。

### 受け入れ条件（仕様書のまま）

1. `Runtime/EditorLink/` の `Gizmo*.cpp`（`GizmoController.cpp` と分けた先）は、どれも 400 行以下（NFR-12 の `App/` と同じ上限）。L1 の検査（`Tests/Check-SourceSize.ps1`）で確かめる。
2. `GizmoController.h` を include する側と `Tests/Runtime.Tests/EditorLink/GizmoControllerTests.cpp` を変えずに L0 のビルドが通る（`git diff --stat` で差が無い）。
3. 分ける前と動きが同じ: 分ける前から在る `GizmoControllerTests`（L1）と、ギズモの UI 自動化（L2。`FullyQualifiedName~Gizmo`）が、期待値と許容値を書き換えずにすべて PASS。

### 作るファイルとクラス

分けた先は `Runtime/EditorLink/` の直下に置く（`Picking`、`SelectionBounds` と同じ並び）。名前空間は `GizmoController` と同じ。新しいファイルは `Runtime/EditorLink/EditorLink.vcxproj` の `GizmoController.cpp`、`GizmoController.h` の行の隣に足す。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| EditorLink | `Runtime/EditorLink/GizmoController.h/.cpp`（変える） | `GizmoController` | 窓口として残す。道具の状態（`tool`、`pivot`、`space`、`snap`、`ctrl_down`、`selection`、`primary`、`selection_dirty`）、`SetSnap`、`SetTool`、`SetSelection`、`RequestCancel`、`HandleMessage`、`Draw`、`DrawGizmo`、`PrepareGizmo`、`UsesLocalAxes`、`SendEnvelope`、`ConsumesForPicking` を持つ。公開の関数の宣言は変えない |
| EditorLink | `Runtime/EditorLink/GizmoMath.h/.cpp`（新しく作る） | `Load`、`Store`、`Inverse`、`FromXm`、`Row` | 分けた先が共有する行列の補助。DirectX の型を使うので `Core/Math.h` には置かない。EditorLink の中だけで使う |
| EditorLink | `Runtime/EditorLink/GizmoHitTest.h/.cpp`（新しく作る） | `ComputeScreenFactor`、`GetScreenPoints` と `IsOverHandle` の計算、`ToClip`、`ToScreen`、`DistanceToSegment` | 画面上の当たり判定。状態を持たない自由関数にし、ギズモの行列、ビュー射影、道具を引数で受ける。約 220 行 |
| EditorLink | `Runtime/EditorLink/GizmoInput.h/.cpp`（新しく作る） | `GizmoInput` | 入力の受け取り（`HandleInput`、`BeforeFrame` の中身）と、入力の状態（`pending_input`、`left_down_fed`、`press_on_gizmo`、`cancel_requested`、`force_release`、`ignore_using`、`reset_imguizmo`）。約 80 行 |
| EditorLink | `Runtime/EditorLink/GizmoTargets.h/.cpp`（新しく作る） | `GizmoTargets` | 対象の収集とギズモの行列（`CollectTargets`、`ComputeGizmoMatrix` の中身、`GetWorld`、`MakeGizmoMatrix`）と、その状態（`targets`、`center_valid`、`center_cache`、`center_cache_worlds`）。約 110 行 |
| EditorLink | `Runtime/EditorLink/GizmoDrag.h/.cpp`（新しく作る） | `GizmoDrag` | ドラッグと送信（`BeginDrag`、`ApplyDrag`、`WriteTransforms`、`SendState`、`CancelDrag` の中身、`ToVector3(DirectX::FXMVECTOR)`、`ToQuaternion`、`Same`、`MakeState`）と、その状態（`dragging`、`session`、`gizmo_start`、`gizmo_start_inverse`、`gizmo_current`）。約 190 行 |
| EditorLink | `Runtime/EditorLink/EditorLink.vcxproj`（足す） | — | 新しい `.cpp` と `.h` の行 |
| Tests | `Tests/Check-SourceSize.ps1`（足す） | — | `Runtime/EditorLink/Gizmo*.cpp` が 400 行以下かの検査 |

- 分け方は、下の「関数と、使うメンバーの表」に従う。関数の本体は、この作業の計画を書くときには読んでいない（74〜98 行を除く）。着手するときに読み直し、表と違うところは実装者が自己解決する（D-PH-41）。
- 分けた部品どうしは、互いを参照しない。窓口（`GizmoController`）が、要る値を引数で渡し、結果を受け取る（例: `BeforeFrame` は `ctrl_down` と `dragging` を使い、`CancelDrag` は入力の `force_release`、`ignore_using`、`reset_imguizmo` を書く）。
- 新しい仕組み（イベント、インターフェース、自己登録）は作らない。この要件は分けるだけ（D-PH-57）。
- `GizmoController.h` に、今より重い include を足さない（D-ENG-35）。分けた先のヘッダーは、EditorLink の中だけで使う。
- 毎フレームのヒープ確保を足さない（D-ENG-37）。`targets` などの配列は、今と同じ場所で確保したまま使い回す。テスト「idle gizmo frames (no drag) do not allocate」が見張る。
- `Runtime/RenderPipeline/EditorOverlay/` の `VolumeGizmoRenderer` は対象にしない。

関数と、使うメンバーの表（M は読み書きするメンバー、C は呼ぶメンバー関数、H は無名名前空間の補助。メンバーの頭の文字は組: a = 送信とシーン、b = 道具の状態、c = 入力、d = 対象、e = ドラッグ）:

```
ComputeScreenFactor [226-261] H: Add Row ToClip
ctor [262-272] M: b:selection c:pending_input d:center_cache_worlds d:targets
SetSnap [273-283] M: b:snap
SetTool [284-297] M: b:pivot b:selection_dirty b:space b:tool | C: RequestCancel
SetSelection [298-310] M: b:primary b:selection b:selection_dirty | C: RequestCancel
RequestCancel [311-318] M: c:cancel_requested e:dragging
HandleMessage [319-375] C: GetScreenPoints SendEnvelope SetSelection SetSnap SetTool
HandleInput [376-397] M: c:pending_input
BeforeFrame [398-454] M: b:ctrl_down c:cancel_requested c:force_release c:left_down_fed c:pending_input e:dragging | C: RequestCancel
Draw [455-463] C: DrawGizmo
UsesLocalAxes [464-469] M: b:space b:tool
CollectTargets [470-509] M: b:selection d:targets | H: GetWorld
ComputeGizmoMatrix [510-555] M: a:mesh_bounds b:pivot b:primary b:selection b:selection_dirty d:center_cache d:center_cache_worlds d:center_valid d:targets | C: UsesLocalAxes | H: MakeGizmoMatrix Row
DrawGizmo [556-638] M: a:get_scene b:ctrl_down b:snap b:space b:tool c:cancel_requested c:ignore_using c:reset_imguizmo d:targets e:dragging e:gizmo_current | C: ApplyDrag BeginDrag CancelDrag CollectTargets ComputeGizmoMatrix SendState
BeginDrag [639-679] M: b:space b:tool d:targets e:dragging e:gizmo_current e:gizmo_start e:gizmo_start_inverse e:session | C: SendEnvelope | H: GetWorld Inverse MakeState
ApplyDrag [680-720] M: b:tool d:targets e:gizmo_current e:gizmo_start_inverse | C: WriteTransforms | H: Load ToQuaternion ToVector3
WriteTransforms [721-742] M: d:targets | H: Same
SendState [743-778] M: d:targets e:session | C: SendEnvelope | H: MakeState Same
CancelDrag [779-796] M: c:force_release c:ignore_using c:reset_imguizmo d:targets e:dragging e:session | C: SendEnvelope WriteTransforms
SendEnvelope [797-804] M: a:send
PrepareGizmo [805-824] M: a:get_scene b:tool e:dragging e:gizmo_current | C: CollectTargets ComputeGizmoMatrix
GetScreenPoints [825-857] C: PrepareGizmo UsesLocalAxes | H: Add Normalized Row Scale ToScreen
IsOverHandle [858-980] M: b:tool | C: PrepareGizmo UsesLocalAxes | H: Add DistanceToSegment Dot Normalized Row Scale Subtract ToScreen
ConsumesForPicking [981-1007] M: c:press_on_gizmo | C: IsOverHandle
```

### 手順

1. **着手の条件を確かめる。** 「移動・回転・拡大ギズモ」（FR-SV-05）の状態が「検証済み」であること（`pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1 -All`）。`Get-PlanReady.ps1` は「実装済み・未検証」も先に要るものがそろったとみなすので、ここで確かめる。検証済みでなければ、進める役が FR-SV-05 の動作検証（03 の作業の計画）を先に実行し、`Set-PlanStatus.ps1` で状態を書く。FAIL なら、この要件を保留（状態は「未着手」のまま、補足に「保留: 理由」）にして報告する（分けたせいかどうかが分からなくなるため）。
2. **分ける前の結果を残す。** `Build\tests\Debug\Runtime.Tests.exe -sf="*GizmoControllerTests*"` と `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~Gizmo"` を実行し、件数と結果を `Build/baseline-gizmo.txt` に残す。どちらかが PASS でなければ、分ける前に止めて報告する。
3. **検査を先に作る。** `Tests/Check-SourceSize.ps1` に下の検査を足し、FAIL（`GizmoController.cpp` が 400 行超）になることを確かめる（[development-rules](../../development-rules.md) §4 の「失敗を確認」）。
4. **1 つずつ移す。** `GizmoMath`、`GizmoHitTest`、`GizmoInput`、`GizmoTargets`、`GizmoDrag` の順。1 つ移すたびに `pwsh -NoProfile -File Tools/sd.ps1 build -Project EditorLink` と `-Project Runtime.Tests` でビルドし、手順 2 の L1 のテストを回す。移すのは切り貼りだけにし、式と分岐の順は変えない。コメントは一緒に移す。
5. `GizmoController.cpp` に残った分が 400 行以下であることを検査で確かめる。
6. `pwsh -NoProfile -File Tools/Format-Changed.ps1` で整形し、`pwsh -NoProfile -File Tools/Gen-CompileCommands.ps1` で clangd 用のファイルを作り直す（`.vcxproj` を変えたため）。
7. Runtime.exe をビルドし（`-Project Runtime`）、手順 2 の L2 のテストを回す。

### テストコード

この要件は動きを変えないので、新しい単体テストは書かない。動きは、今ある `GizmoControllerTests`（L1）とギズモの UI 自動化（L2）で確かめる。`Tests/Check-SourceSize.ps1` には、`App/` の検査の後ろに次を足す（冒頭のコメントにも 1 行足す。`RunTests.bat` の結果の行のラベルは変えない）。

```powershell
$editorLink = Join-Path $Root 'Runtime/EditorLink'
foreach ($f in Get-ChildItem -LiteralPath $editorLink -Filter 'Gizmo*.cpp') {
    $n = Get-LineCount $f.FullName
    if ($n -gt 400) { $errors.Add("EditorLink/$($f.Name) has $n lines (limit 400)") }
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 400 行以下 | `pwsh -NoProfile -File Tests/Check-SourceSize.ps1` が終了コード 0 | 出力の行 |
| (2) 呼び出し側を変えない | `Tools/sd.ps1 build -Project Runtime` と `-Project Runtime.Tests` が通る。`git diff --stat <着手の前のコミット> -- Runtime/Runtime Tests/Runtime.Tests/EditorLink/GizmoControllerTests.cpp` に差が無い | ビルドの結果の行と、`git diff --stat` の出力 |
| (3) 動きが同じ | `Build\tests\Debug\Runtime.Tests.exe -sf="*GizmoControllerTests*"` が failed 0。`dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~Gizmo"` がすべて PASS。件数が手順 2 の `Build/baseline-gizmo.txt` と同じ。`git diff --stat <着手の前のコミット> -- Tests/` は `Check-SourceSize.ps1` だけ | テストの出力の最後の行 |

### 実装で確かめること

- **`FullyQualifiedName~Gizmo` は 1 つの名前の絞り込み。** `GizmoIntegrationTests`、`GizmoUiTests`、`GizmosMenuScreenshotUiTests` に当たる（`RunTests.bat` の引数には `|` を入れられないため、1 つの名前にした）。
- **`GizmoControllerTests` はスイートを持たない。** doctest の `-sf`（ソースファイルの絞り込み）で回す。
- **`/WHOLEARCHIVE` と自己登録。** 分けた先に自己登録のマクロは無い見込み。あれば、今のリンクの設定で落ちないことをビルドで確かめる。
- **警告。** 自分のコードの警告が 1 つでもあれば L0 は FAIL（D-ENG-44）。移した関数の未使用の引数や、無名名前空間に残った未使用の補助に気を付ける。

### 作る順番の注意

- 算術の整理（NFR-13）の後に作る。先に分けると、ローカルな `Float3` の演算を分けた先のファイルにも配ることになる。
- `GizmoController.cpp` は、09 より後ろのまとまりの未着手の要件が変える予定は無い（`Get-PlanFileOverlap.ps1` で確かめる）。

### 先に要るもの

- 算術の整理（NFR-13。`GizmoController.cpp` のローカルな演算を先に消す）。
- 移動・回転・拡大ギズモ（FR-SV-05。検証済みにしてから着手する。手順 1）。
- Runtime の起動処理の分割（NFR-12。`Tests/Check-SourceSize.ps1` と、`RunTests.bat` の L1 の行）。

### 確認したいこと

なし（分け方は D-PH-57 と、この作業の計画で決めた。実装中に決まっていない細部に当たったら、実装者が自己解決する。D-PH-41）。
