# FR-PFB-03 ランタイムでの展開

| 項目 | 内容 |
|---|---|
| まとまり | [17 Prefab](../17_Prefab.md) |
| 仕様書 | [32_Prefab](../../仕様書/エディタ/32_Prefab.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[32_Prefab](../../仕様書/エディタ/32_Prefab.md)）、D-SCOPE-15、D-EDT-45、D-EDT-46 から作った。

### 受け入れ条件（仕様書のまま）

1. ランタイムの単体テスト: Prefab 1 つとそのインスタンス 2 つ（片方は位置を上書き）を持つシーンを読むと、エンティティの数、名前、親子、上書きした値と上書きしない値が期待どおりになる。2. ランタイムの単体テスト: 同じシーンを 2 回読むと、展開したエンティティの ID が同じ。3. ランタイムの単体テスト: 元の Prefab が無いインスタンスがあっても読み込みが成功し、ほかのエンティティができる

### 今の形（2026-12-05 に調べた）

- シーンの YAML は `Runtime/Asset/SceneFile.cpp` の `ParseSceneYaml` が `SceneFileData` に読み、`Runtime/Scene/SceneLoader.cpp` の `LoadSceneYaml` が `BuildWorld` に渡す。エディタとの同期のシーンの入れ替えは `Runtime/Scene/WorldSwap.cpp` が同じ `LoadSceneYaml` を通る。
- GUID からパスは `Runtime/Asset/AssetRegistry.h` の `FindPath`。
- PrefabInstance（クラス ID 1001）のドキュメントは、今は登録の無い型として捨てている。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Runtime/Asset/PrefabExpander.h` / `.cpp`（足す） | `Asset::ExpandPrefabs`、`PrefabTextSource` | `SceneFileData` の PrefabInstance を、元の Prefab の YAML（`PrefabTextSource` で GUID から引く）と上書きから、GameObject とコンポーネントのドキュメントに置き換える。ID は、インスタンスの fileID と元の fileID から決まった計算で作る。元が無ければ空の「Missing Prefab」にしてログに警告を出す |
| Asset | `Runtime/Asset/SceneFile.h` / `.cpp`（変える） | `ParseSceneYaml(text, source)` | 引数に `PrefabTextSource` を足した形を足し、読んだあとに `ExpandPrefabs` を呼ぶ。今の 1 引数の形は、Prefab の無いシーン用に残す |
| Scene | `Runtime/Scene/SceneLoader.cpp`（変える） | `LoadSceneYaml` | `AssetRegistry` からファイルを読む `PrefabTextSource` を渡す（Scene のワールドの作り方は変えない） |
| Runtime.Tests | `Tests/Runtime.Tests/Asset/PrefabExpanderTests.cpp`（足す） | — | 受け入れ条件の 3 つ。Prefab の YAML はテストの中の文字列で渡す |

### 手順

1. テストを先に書き、失敗を確かめる。
2. `PrefabExpander` を足し、`ParseSceneYaml` から呼ぶ。
3. `LoadSceneYaml` に、`AssetRegistry` から読む `PrefabTextSource` を渡す。
4. `Runtime.Tests` の `*Prefab*` と、シーンの読み込みのテスト（`*Scene*`）を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/Asset/PrefabExpanderTests.cpp
TEST_CASE("Prefab instances are expanded with overrides")
{
    const auto source = MakeTextSource({{kBoxGuid, kBoxPrefabYaml}});   // GUID から YAML の文字列
    const auto file = Asset::ParseSceneYaml(kTwoInstancesSceneYaml, source);
    REQUIRE(file);
    CHECK(CountEntities(*file, "Box") == 2);
    CHECK(PositionOf(*file, "Box", 0) == Vec3{0, 0, 0});    // 上書きしない
    CHECK(PositionOf(*file, "Box", 1) == Vec3{3, 0, 0});    // 上書きした
}

TEST_CASE("Expanded entity ids are the same on every load")
{
    const auto source = MakeTextSource({{kBoxGuid, kBoxPrefabYaml}});
    CHECK(EntityIds(*Asset::ParseSceneYaml(kTwoInstancesSceneYaml, source)) ==
          EntityIds(*Asset::ParseSceneYaml(kTwoInstancesSceneYaml, source)));
}

TEST_CASE("Missing prefab does not stop loading")
{
    const auto file = Asset::ParseSceneYaml(kMissingPrefabSceneYaml, MakeTextSource({}));
    REQUIRE(file);
    CHECK(CountEntities(*file, "Ground") == 1);
}
```

- 定数の名前（`kBoxGuid` など）は、`Test-CodeStyle.ps1` の `kXxx` の検査に合わせて直す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| インスタンス 2 つの数、名前、親子、上書きした値と上書きしない値 | `sd.ps1 build -Project Runtime.Tests` のあと `Build\tests\Debug\Runtime.Tests.exe -tc="*Prefab*"` | doctest の結果の行 |
| 2 回読んで ID が同じ | 同じコマンド | doctest の結果の行 |
| 元の Prefab が無くても読み込みが成功する | 同じコマンド | doctest の結果の行 |
| （規約）警告 0 | `sd.ps1 build -Project Asset` | 結果の 1 行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 展開した ID の計算（インスタンスの fileID と元の fileID を混ぜる）が、エディタ側（FR-PFB-02 の `PrefabInstanceBuilder`）の ID と同じになるか。エディタの選択とランタイムのエンティティの対応が合わなければ、実装せずに報告する。
- 同期の差分（SyncDoc）でインスタンスの上書きが変わったとき、そのインスタンスだけを展開し直せるか。全体送りに頼るなら、その旨を報告する。
- Prefab Mode（FR-PFB-09）の保存していない中身を、ディスクの `.prefab` でなくエディタから送る必要があるか。

### 先に要るもの

- シーンの PrefabInstance（FR-PFB-02。ドキュメントの形）
- エディタ側のデータ保持（FR-ECS-06。シーンの YAML の読み込み）

### 確認したいこと

- 無い（展開の場所は D-EDT-46 で決まった）。
