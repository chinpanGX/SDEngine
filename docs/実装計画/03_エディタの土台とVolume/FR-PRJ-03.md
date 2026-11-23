# FR-PRJ-03 ファイル監視とホットリロード

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) のホットリロードの分担、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ファイルを書き換えて 1 秒以内に反映される。
2. 測り方は FR-RHI-05 と同じ: 書き換えた時刻（ファイルの最終更新時刻）から反映完了のイベントまでを 10 回測り、最大値が 1.0 秒以下で判定し、10 回の値をすべて記録する。
3. ファイル監視の遅れで最大値が不安定なら中央値に替えるかは、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。
4. シェーダは、FR-RHI-05 の仕組みがエディタ接続中も動くことを確かめる。

### 作るファイルとクラス（名前と役割だけ）

分担（3.5 節）: ドキュメント（シーン、Profile、Material）と `.meta` と一覧はエディタが監視し、外部の変更を編集として取り込んでメッセージで届ける。ソースのアセット（テクスチャ、glTF、HLSL）はランタイムが監視する。シェーダの監視と再コンパイルは FR-RHI-05 のもの（見張るのは元のフォルダ `Runtime/Shaders/`。D-ENG-57 で D-ENG-52 の「コピー先を見張る」を直した）を使い、ここでは作らない。

反映完了のイベントは、Profile は `SyncBegin` の `reason` を `DocumentReload` にして全体を送り直し、その `epoch` の `SyncApplied` を受けた時点（`Ack` ではない。D-EDT-32 (1)、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)）、テクスチャはランタイムが GPU のリソースを差し替えたときに送る新しいイベント `AssetReloaded{guid, kind}`（21 3.4 節。仮 ID D-EDT-23。この要件で作る）にする。シェーダの再コンパイルの完了はエディタに送らず、ランタイムのログで確かめる（D-EDT-32 (1)）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Editor.Core | `Assets/AssetWatcher.cs` | `SDEngine.Editor.Core.Assets.AssetWatcher` | `Assets/` の追加・変更・削除を監視し、Project の一覧と `.meta`（GUID と .meta、FR-PRJ-05 の `AssetDatabase`）に反映する。エディタが自分で書いたファイルの変更は無視する |
| Editor.Core | `Assets/DocumentReloader.cs` | `DocumentReloader` | Profile などのドキュメントの外部の変更を読み直し、編集として取り込んでランタイムへ送る。Volume Profile の再読み込みは、`SyncBegin` の `reason` を `DocumentReload` にして全体を送り直す（D-EDT-32 (1)）。未保存の編集があれば、「ファイルの内容を読み込む」と「自分の編集を残す」の 2 つで確認を出す（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)） |
| Asset | `TextureReloader.h/.cpp` | `TextureReloader` | テクスチャのファイルの変更を FR-RHI-05 の `FileWatcher` で受け、内容の指紋が前回と同じなら飛ばして読み直す。CPU のデータを返す（D-ENG-53） |
| RenderPipeline | テクスチャの GPU リソースの差し替え | — | 読み直したテクスチャを、フェンスを待ってから差し替え、差し替えた GUID を返す（D-ENG-53） |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す）、`EditorSession`（足す） | `AssetReloaded`（evt） | 本文は `{guid, kind}`（`kind` は `Texture` などのアセットの種類）。Runtime.exe が差し替えの完了を受けて、エディタにつながっていれば送る。登録したら `Tools/sd.ps1 protocol` で生成物を書き直す（D-EDT-20） |
| Editor.Core | `Assets/AssetReloadedHandler.cs` | `AssetReloadedHandler` | FR-EDT-03 の `RuntimeEventRouter` の `AssetReloaded` の受け手。受けた時刻を記録し、統合テストが最終更新時刻との差を読む |
| Asset | `AssetRegistry`（FR-PRJ-05）の監視 | — | ランタイムのファイル監視で `.meta` の追加、削除、移動を GUID の表に反映する（[02_規約](../../仕様書/基盤/02_規約.md) §3.4） |
| Runtime.exe | 接続していないとき（ヘッドレス）のドキュメントの監視 | — | 接続中は監視しない（3.5 節） |
| Editor.Tests / 統合テスト | `Assets/AssetWatcherTests.cs`、`Assets/DocumentReloaderTests.cs` と、反映時間を測る統合テスト（L2-i） | xUnit | 一覧の反映、競合の確認、Profile・テクスチャの反映時間 |
| Editor.Core、EditorLink | `Editor/Editor.Core/Protocol/protocol.json` | `SyncBegin` の `reason` | `DocumentReload` を足す（値は 9。`Manual` の後ろ。protocol.json）。ファイル監視でドキュメントを読み直したときの全体同期に使う（D-EDT-32 (1)） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1、2. 1 秒以内に反映（10 回の最大値） | 統合テストで、Profile とテクスチャのファイルをそれぞれ 10 回書き換え、最終更新時刻から反映完了（Profile は `DocumentReload` の全体同期のその `epoch` の `SyncApplied`、テクスチャは `AssetReloaded`。D-EDT-32 (1)）までを測る。最大値が 1.0 秒以下。テクスチャは GPU を使って起動する（D-TST-10） | `Build/test-log.txt` に 10 回の値と最大値、`Build/test-results.txt` |
| 3. 最大値が不安定なときの扱い | 10 回の値と中央値を記録して、最後の人の確認に回す | `Build/test-log.txt` |
| 4. シェーダはエディタ接続中も FR-RHI-05 が動く | エディタに接続した Runtime.exe で HLSL を書き換え、FR-RHI-05 の再コンパイルの完了をランタイムのログで確かめる（D-EDT-32 (1)）。エディタがシェーダの変更をランタイムへ送っていない | 同上 |
| （補助）一覧の反映と競合 | `AssetWatcherTests`: 外部で追加・削除・変更したファイルが一覧と `.meta` に反映され、自分で書いたファイルは無視される。`DocumentReloaderTests`: 未保存の編集があるとき、2 つの選択肢のそれぞれで結果が正しい | `Build/test-log.txt` の xUnit の結果 |

### 先に要るもの

- シェーダのホットリロードと PSO キャッシュ（FR-RHI-05。`FileWatcher` と測り方）、bindless とテクスチャ読み込み（FR-RHI-04）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、GUID と .meta（FR-PRJ-05）、Volume Profile の保存と読み込み（FR-VOL-02）
- 編集結果とランタイム応答のやり取り（FR-EDT-03）、シーン全体送信と差分同期（FR-EDT-14）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 反映完了のイベント: Profile は `DocumentReload` の全体同期の `SyncApplied`（`Ack` から D-EDT-32 (1) で置き換えた）、テクスチャはランタイムが GPU のリソースを差し替えたときに送る `AssetReloaded`（2026-11-23 に足した。下の「決めたこと（2026-11-23）」）。FR-RHI-05 の測り方と同じ形にそろえる。
2. 未保存の編集があるときの競合の確認: 「ファイルの内容を読み込む」と「自分の編集を残す」の 2 つにする。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. テクスチャの反映完了は、新しいイベント `AssetReloaded{guid, kind}` でエディタに知らせる（仮 ID D-EDT-23。21 3.4 節に足した）。FR-RHI-05 の再コンパイルの完了はエディタに送らないため、この要件でメッセージを作る。
2. `Ack` を作るのは FR-EDT-14（以前の「FR-EDT-03」を直した）。Profile の反映完了には使わない（D-EDT-32 (1)）。シェーダの監視先は D-ENG-57 の元のフォルダ。
