# FR-PLAY-02 キーでのクリップの切り替え

| 項目 | 内容 |
|---|---|
| まとまり | [11 再生中の操作](../11_再生中の操作.md) |
| 仕様書 | [31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[31_再生中の入力とカメラ](../../仕様書/エディタ/31_再生中の入力とカメラ.md) §2）、D-PLAY-01、D-PLAY-03、D-ANIM-04、D-ECS-09、規約から作った。

### 受け入れ条件（仕様書のまま）

CPU テスト: 入力を注入し、システムを 1 回動かした結果を比べる。

1. Clip Key Input を付けたエンティティの Current Clip が、1 キーで 0、2 キーで 1 になる（テンキーも同じ）。
2. 付けていないエンティティの Animator は変わらない。
3. Clip Key Input を外すと、キーを注入しても変わらない。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/ClipKeyInput.h` | `SDEngine::Scene::ClipKeyInput` | 項目を持たないコンポーネント。型情報の登録（FR-ECS-05）で、Inspector の Add Component の一覧に入る（25_Inspector） |
| Scene | `Scene/ClipKeyInputSystem.h/.cpp` | `SDEngine::Scene::ClipKeyInputSystem` | C++ の ECS のシステム（D-PLAY-03）。`PlayInput`（FR-PLAY-01）を読み、`ClipKeyInput` と `Animator` を両方持つエンティティだけについて、1 キーで Current Clip を 0、2 キーで 1 にする。キーと番号の対応はシステムに固定で書く（上の数字とテンキーの両方）。Animator のシステムより前に動くよう、自己登録のときに段階と順番を書く（FR-ECS-03）。動く時の区別は「再生中だけ」（D-ECS-09 の既定） |
| テスト | `Tests/Runtime.Tests/Scene/ClipKeyInputSystemTests.cpp` | — | 受け入れ条件 1〜3 |

- 切り替えそのもの（先頭から再生、範囲の外の扱い）は「再生中のクリップの切り替え」（FR-ANIM-04）が行う。このシステムは番号を書くだけ。
- 毎フレームの処理なので、定常状態でヒープを確保しない（D-ENG-37、NFR-11）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 1 キーで 0、2 キーで 1（テンキーも） | `ClipKeyInputSystemTests`: `PlayInput` に 4 種類のキー（上の 1、2、テンキーの 1、2）を順に注入し、1 回ずつ動かして Current Clip を確かめる | doctest の結果（`Build/test-log.txt`） |
| 2. 付けていないエンティティは変わらない | 同じテストで、Animator だけのエンティティを並べて置き、Current Clip が変わらないことを確かめる | doctest の結果 |
| 3. 外すと変わらない | 同じテストで `ClipKeyInput` を外してからキーを注入し、変わらないことを確かめる。別のエンティティに付け替えると、そちらが変わることも確かめる（31 §1） | doctest の結果 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- 再生中の入力の受け取り（FR-PLAY-01）
- 再生中のクリップの切り替え（FR-ANIM-04）
- Animator コンポーネントとボーン更新（FR-ANIM-02）
- コンポーネントの型情報（Reflection）登録（FR-ECS-05）、Add Component（FR-INS-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

なし（確認したいことは無かった。仕様書と決定で足りる）。
- 並びの問題（D-PH-16）: 「再生中のキー入力」（FR-PLAY-01）と FR-PLAY-02 は互いに依存するので、続けて作り、受け入れ条件は 2 つがそろってから一緒に確かめる。
