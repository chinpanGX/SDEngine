# FR-PLC-01 作成物の注視点への配置

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [28_配置](../../仕様書/エディタ/28_配置.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[28_配置](../../仕様書/エディタ/28_配置.md) §2、3.4 節）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の停止中のメニューからの作成、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 作成位置の CPU テスト（ランタイム停止中の位置を含む）。

要件は「メニューから作ったものは Scene View の注視点に置く。ランタイムが止まっている間は、エディタが最後に受け取った注視点（`ViewCamera` イベントの値）に作る。一度も受け取っていなければ原点に作る」。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `View/ViewCameraState.cs` | `SDEngine.Editor.Core.View.ViewCameraState` | `ViewCamera` イベントで届いた注視点を記録する（ランタイムが止まっても値を持つ） |
| Editor.Core | `Placement/PlacementService.cs` | `PlacementService` | 作成位置を返す: 記録した注視点、無ければ原点 |
| Editor.Core | `Commands/CreateEntityCommand.cs`（FR-HIE-03） | 作成位置の指定 | 作成メニューで作るエンティティの Transform に、`PlacementService` の位置を入れる |
| Editor.Tests | `Placement/PlacementServiceTests.cs` | xUnit | 下の動作検証 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 作成位置の CPU テスト（接続中） | `PlacementServiceTests`: `ViewCamera` で注視点を与えてから作成メニューで作り、Transform の位置が注視点と一致する | `Build/test-log.txt` の xUnit の結果 |
| 1. 作成位置の CPU テスト（停止中） | 接続を切った状態で作り、最後に受け取った注視点に作られる | 同上 |
| 1. 作成位置の CPU テスト（一度も受け取っていない） | `ViewCamera` を 1 度も受け取らずに作り、原点に作られる | 同上 |

### 先に要るもの

- Hierarchy の作成メニュー（FR-HIE-03）
- Scene View のカメラ操作（FR-SV-03。注視点と `ViewCamera`）、ランタイム停止時の継続と再起動（FR-EDT-15）

### 確認したいこと（決まるまで作業の計画に書かない）

1. 親を持つエンティティとして作るとき（Hierarchy でエンティティを右クリックして作る場合。[FR-HIE-03](FR-HIE-03.md) の確認したいこと 3）の位置。おすすめ: ワールドの位置を注視点にし、ローカルの位置は親の逆行列で求める。
