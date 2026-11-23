# FR-VOL-03 テスト用ダミーオーバーライド

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-02、決定記録（D-EDT-19。UI テストの選択）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集と保存ができる（保存の往復は完全一致）。
2. ViewModel テストで、Add Override の候補一覧にダミー 2 種が含まれる。
3. 追加 → 値の編集 → 保存 → 読み込みの往復で、値が完全一致する。
4. ダミー 2 種で、D-VOL-02 の型（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve、Vector2、Vector4。Vector2 は D-VOL-12、Vector4 は D-VOL-15 で足した）をすべて使う。Vector4 は、足すカラーグレーディング効果（FR-PP-04）でダミーに足して確かめ、この要件の番では残りの 9 型で判定する（D-VOL-16）。
5. Add Override のメニューに出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。画素は比べない）で確かめる。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `Volume/Overrides/DummyOverrideA.h/.cpp`（FR-INS-06 で作った最小の形を広げる）、`Volume/Overrides/DummyOverrideB.h/.cpp` | `DummyOverrideA`、`DummyOverrideB`（`VolumeComponent` の派生） | この要件の番では、2 つ合わせて Vector4 を除く 9 型をすべて持つ。Vector4 のパラメータは、Vector4 の型を足すカラーグレーディング効果（FR-PP-04）で 1 つ足し、10 型にする（D-VOL-15、D-VOL-16）。カテゴリは Post-processing（D-VOL-10）。自己登録のマクロ `SDENGINE_VOLUME_COMPONENT`（FR-VOL-01）で登録し（D-EDT-09）、既存のファイルを触らない。`schema.json` の `volumeOverrides` の節に載り（D-VOL-14）、エディタの Add Override の候補になる。Add Component の候補（`components`）には出ない。本物のオーバーライドを足したあとも、Release でも候補に出し続ける |
| Runtime.Tests | `RenderPipeline/DummyOverrideTests.cpp` | doctest | 2 種が自己登録の一覧にあり、パラメータの型が 9 型（Vector4 を除く）をすべて含む。FR-PP-04 で 10 型に広げる（D-VOL-16） |
| Editor.Tests | `Inspector/DummyOverrideTests.cs` | xUnit | Add Override の候補一覧にダミー 2 種があること。追加 → 値の編集 → 保存 → 読み込みの往復 |
| Editor.UiTests | `VolumeInspectorUiTests.cs` | xUnit ＋ FlaUI | Add Override のメニューに 2 種が出る。Volume を持つテストシーンを `--test-scene` で読み、`--select <Volume のエンティティ名>`（D-EDT-19。FR-INS-05 で作る）で選んだ状態で起動する |

### 動作検証（受け入れ条件ごと）

受け入れ条件はすべて FR-VOL-03 の中で確かめる（Volume の Inspector、FR-INS-06 はこの前にある。D-PH-14）。FR-INS-06 が最小の形で作った `DummyOverrideA` を広げる（D-PH-17）ので、FR-INS-06 のテストも回し直し、2 つを一緒に確かめる（D-PH-16）。

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 編集と保存ができる（往復は完全一致） | `DummyOverrideTests`（C#）で、2 種を足した Profile を保存し、読み込み直して完全一致 | `Build/test-log.txt` の xUnit の結果 |
| 2. 候補一覧にダミー 2 種 | Add Override の ViewModel の候補にダミー 2 種がある（リポジトリの `schema.json` を使う）。同じ `schema.json` で、Add Component（FR-INS-04）の候補にダミー 2 種が無いことも確かめる（D-VOL-14） | 同上 |
| 3. 追加 → 編集 → 保存 → 読み込みの往復 | 2 種を追加し、全パラメータの値と override を変え、保存して読み込み直して完全一致 | 同上 |
| 4. 型をすべて使う | `DummyOverrideTests`（C++）で、2 種のパラメータの型の集合が 9 型（Vector4 を除く）と一致する。Vector4 は FR-PP-04 で足し、そこで 10 型と一致することを確かめる（D-VOL-16） | `Build/test-log.txt` の doctest の結果 |
| 5. Add Override のメニューに出る | UI 自動化で Editor.exe を `--test-scene` と `--select` で Volume を選んだ状態で起動し（D-EDT-19）、Add Override を開き、2 種の項目（AutomationId と名前）がある | `Build/test-log.txt` の UI 自動化の結果 |

### 先に要るもの

- Volume のコア（FR-VOL-01）、Volume Profile の保存と読み込み（FR-VOL-02）、Volume の Inspector（FR-INS-06。Add Override の画面）
- 型情報の書き出しと Inspector 生成（FR-EDT-02）、`Tests/Editor.UiTests/`（D-TST-09。UI 自動化を最初に使う要件で作る）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 名前とカテゴリ: テスト用と分かる `DummyOverrideA`、`DummyOverrideB` にし、カテゴリは既存の Post-processing に入れる（5 つ目のカテゴリを作らない）。
2. 本物のオーバーライドを足したあとも、ダミーを Add Override に出し続ける（受け入れ条件 5 は Release の Editor.exe でも回すため）。
3. 作る順番: D-PH-14 の並べ替えで FR-INS-06 のあとになったので、受け入れ条件 2、3、5 も FR-VOL-03 の中で確かめ、分けない。
- 並びの問題（D-PH-16）: 「Volume の Inspector」（FR-INS-06）と互いに依存するので、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。
