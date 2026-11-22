# FR-VOL-03 テスト用ダミーオーバーライド

| 項目 | 内容 |
|---|---|
| まとまり | [04 Volume のコアと Inspector](../04_VolumeのコアとInspector.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-02、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 編集と保存ができる（保存の往復は完全一致）。
2. ViewModel テストで、Add Override の候補一覧にダミー 2 種が含まれる。
3. 追加 → 値の編集 → 保存 → 読み込みの往復で、値が完全一致する。
4. ダミー 2 種で、D-VOL-02 の型（Float、ClampedFloat、MinFloat、Color、Bool、Enum、Texture、Curve）をすべて使う。
5. Add Override のメニューに出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。画素は比べない）で確かめる。

### 作るファイルとクラス（名前と役割だけ）

ダミーの名前とカテゴリは確認したいこと 1。表では「ダミー 1」「ダミー 2」と書く。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline（案。[FR-VOL-01](FR-VOL-01.md) の確認したいこと 1） | `Volume/Overrides/` の 2 ファイル | ダミー 1、ダミー 2（`VolumeComponent` の派生） | 2 つ合わせて D-VOL-02 の 8 型をすべて持つ。自己登録のマクロで登録し（D-EDT-09）、既存のファイルを触らない。型情報に載り、エディタの Add Override の候補になる |
| Runtime.Tests | `RenderPipeline/DummyOverrideTests.cpp` | doctest | 2 種が自己登録の一覧にあり、パラメータの型が 8 型をすべて含む |
| Editor.Tests | `Inspector/DummyOverrideTests.cs` | xUnit | Add Override の候補一覧にダミー 2 種があること。追加 → 値の編集 → 保存 → 読み込みの往復 |
| Editor.UiTests | `VolumeInspectorUiTests.cs` | xUnit ＋ FlaUI | Add Override のメニューに 2 種が出る |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 編集と保存ができる（往復は完全一致） | `DummyOverrideTests`（C#）で、2 種を足した Profile を保存し、読み込み直して完全一致 | `Build/test-log.txt` の xUnit の結果 |
| 2. 候補一覧にダミー 2 種 | Add Override の ViewModel の候補にダミー 2 種がある | 同上 |
| 3. 追加 → 編集 → 保存 → 読み込みの往復 | 2 種を追加し、全パラメータの値と override を変え、保存して読み込み直して完全一致 | 同上 |
| 4. 8 型をすべて使う | `DummyOverrideTests`（C++）で、2 種のパラメータの型の集合が 8 型と一致する | `Build/test-log.txt` の doctest の結果 |
| 5. Add Override のメニューに出る | UI 自動化で Editor.exe を起動し、Volume を選んで Add Override を開き、2 種の項目（AutomationId と名前）がある | `Build/test-log.txt` の UI 自動化の結果 |

### 先に要るもの

- Volume のコア（FR-VOL-01）、Volume Profile の保存と読み込み（FR-VOL-02）
- Volume の Inspector（FR-INS-06）。受け入れ条件 2、3、5 は Add Override の画面を使う（確認したいこと 3）
- 型情報の書き出しと Inspector 生成（FR-EDT-02）、ランタイム画像の Scene View 表示（FR-SV-01。`Tests/Editor.UiTests/` を作る所）

### 確認したいこと（決まるまで作業の計画に書かない）

1. ダミー 2 種の名前とカテゴリ。オーバーライド名は Unity と同じにする決まり（D-CNV-06）だが、ダミーには Unity の相手が無い。カテゴリは D-VOL-10 の 4 つしか無い。おすすめ: テスト用と分かる名前（例: `DummyOverrideA`、`DummyOverrideB`）にし、カテゴリは既存の Post-processing に入れる（5 つ目のカテゴリを作らない）。
2. 本物のオーバーライドを足したあとも、ダミーを Add Override に出し続けるか。おすすめ: 出し続ける（受け入れ条件 5 は Release の Editor.exe でも回すため、テストの中だけに置けない）。
3. 作る順番。まとまりの表では FR-VOL-03 が Volume の Inspector（FR-INS-06）より前だが、受け入れ条件 2、3、5 は Add Override の画面に依存する。おすすめ: ダミー 2 種と C++ のテストは FR-VOL-03 で作り、受け入れ条件 2、3、5 の確認は FR-INS-06 のあとに行って、そこで状態を「検証済み」にする。
