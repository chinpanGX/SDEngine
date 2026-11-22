# FR-HIE-03 Hierarchy の作成メニュー

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、S-04）、[28_配置](../../仕様書/エディタ/28_配置.md) の S-04、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 作成を Undo できる。

### 作るファイルとクラス（名前と役割だけ）

メニューの項目: Create Empty、3D Object（Cube / Sphere / Plane）、Light（Directional / Point / Spot）、Camera、Volume（Global Volume / Box Volume / Sphere Volume）。右クリックとメニューバーの GameObject の両方から出す。作ったエンティティの名前は Unity と同じ（GameObject、Cube、Sphere、Plane、Directional Light、Point Light、Spot Light、Camera、Global Volume、Box Volume、Sphere Volume）。Hierarchy でエンティティを右クリックして作ったときはその子に、空いた所の右クリックと GameObject メニューでは最上位に作る。位置は原点（作成物の注視点への配置、FR-PLC-01 で注視点に替える）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Hierarchy/CreateMenuViewModel.cs` | `SDEngine.Editor.Core.Hierarchy.CreateMenuViewModel` | 作成メニューの項目とコマンド。右クリックと GameObject メニューが同じものを使う。右クリックしたエンティティを親として渡す |
| Editor.Core | `Hierarchy/EntityTemplates.cs` | `EntityTemplates` | 項目ごとの名前とコンポーネントの組。値は型情報の既定値（FR-INS-03）。3D Object は Transform、Mesh Filter（`mesh` に内蔵のメッシュ）、Mesh Renderer（`materials` に既定のマテリアル）の組で、内蔵プリミティブ（FR-PLC-03）の生成された定数（`BuiltinAssets.g.cs` の固定 GUID と fileID）を指す（Unity と同じ組。仮 ID D-ECS-10）。Volume は Mode と形状だけを変える（Global、Local ＋ Box、Local ＋ Sphere） |
| Editor.Core | `Commands/CreateEntityCommand.cs` | `CreateEntityCommand` | エンティティを作る Undo のコマンド（FR-EDT-08）。親と位置を受ける。GUID はエディタが発番し、Undo のあとの Redo でも同じ GUID を使う（U-04） |
| Editor | Hierarchy の右クリックのメニュー、メインウィンドウの GameObject メニュー | WPF のビュー | `CreateMenuViewModel` につなぐ |
| Editor.Tests | `Hierarchy/CreateMenuViewModelTests.cs`、`Commands/CreateEntityCommandTests.cs` | xUnit | 項目ごとの作成（名前、親、原点）、Undo、Redo |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 作成を Undo できる | `CreateEntityCommandTests`: メニューの全項目について、作成 → Undo でエンティティが消え、Redo で同じ GUID とコンポーネントで戻る。統合テスト（L2-i）で、作成と Undo がランタイムのワールドにも反映される（エンティティ数） | `Build/test-log.txt` の xUnit の結果 |
| （補助）名前と親 | 項目ごとの名前が Unity と同じ。エンティティを右クリックして作るとその子、空いた所と GameObject メニューでは最上位 | 同上 |
| （規約）Undo 可能性 | 「エディタ編集の Undo 可能性」（NFR-05）の対象に作成のコマンドを足す | 同上 |

### 先に要るもの

- Hierarchy のツリー表示と複数選択（FR-HIE-01）、全編集操作の Undo / Redo（FR-EDT-08）、シーン全体送信と差分同期（FR-EDT-14）
- 型情報からの自動表示（FR-INS-03。既定値）、基本コンポーネントの Inspector 表示（FR-INS-05。Light と Camera）
- Volume のコア（FR-VOL-01。Volume のコンポーネント）
- 内蔵プリミティブ（FR-PLC-03。3D Object の Cube / Sphere / Plane が指すメッシュ）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 作る順番: D-PH-14 の並べ替えで内蔵プリミティブ（FR-PLC-03）がこの前に来たので、3D Object の項目もこの要件で作る。
2. FR-PLC-01 より前の作成位置: 原点に作り、FR-PLC-01 で注視点に替える。
3. 名前と親: Unity と同じ名前（GameObject、Cube、Sphere、Plane、Directional Light、Point Light、Spot Light、Camera、Global Volume、Box Volume、Sphere Volume）。エンティティを右クリックして作ったときはその子に、空いた所の右クリックと GameObject メニューでは最上位に作る。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 3D Object のコンポーネントは、Unity と同じく Transform、Mesh Filter、Mesh Renderer にする（メッシュは Mesh Filter の `mesh`。FR-ECS-04。仮 ID D-ECS-10）。
