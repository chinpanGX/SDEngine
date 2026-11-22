# FR-ECS-02 親子関係と Transform システム

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2）、§3.2 の決定（Q-ECS-02、Q-ECS-05、D-ECS-06）、[02_規約](../../仕様書/基盤/02_規約.md) §3.1（左手系・Y-up、回転はクォータニオン、行列の掛け順）、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の「配置と姿勢の CPU 計算」の行、決定記録（D-ENG-59。シーンのファイルの親子。D-ENG-61。型情報のフィールド名）、規約から作った。FR-ECS-01 の `Scene` と FR-ECS-05 の登録の上に作る。

### 受け入れ条件（仕様書のまま）

1. 親子を組んだときのワールド行列の CPU テストが通る。期待値との差は、行列の各要素で ≤ 1e-5（テストの入力の位置は 10 m 以内。[40_検証](../../仕様書/品質/40_検証.md) §3.7 の「配置と姿勢の CPU 計算」の行）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/TransformMath.h/.cpp` | `SDEngine::Scene::ComposeLocalMatrix()`、`MultiplyMatrices()` | Transform の計算に要る分だけを、DirectXMath で Scene の中に書く（02_規約 §3.1。行ベクトル `v * M`、ワールド行列は `S * R * T`）。入力は ValueTypes.h の `Vector3` と `Quaternion`（FR-ECS-05）、出力は `DirectX::XMFLOAT4X4`。`Core/Math.h` は作らない（下の注） |
| Scene | `Scene/Transform.h/.cpp` | `SDEngine::Scene::Transform` | 位置、回転（クォータニオン）、拡大のローカルの値。型は ValueTypes.h の `Vector3`、`Quaternion`（型情報が扱う値の型。FR-ECS-05）。名前は Unity と同じ（D-CNV-06）。メンバ名は `local_position`、`local_rotation`、`local_scale` で、型情報の名前は Unity のシリアライズ名から `m_` を除いた `localPosition`、`localRotation`、`localScale`（D-ENG-61 (7)）、ファイルの名前は `m_LocalPosition`、`m_LocalRotation`、`m_LocalScale`（D-ENG-59 (C)）。`SDENGINE_COMPONENT` で登録する。エディタは手書きの型付きの窓口で触る（20_ECS §3.3「手書きの窓口」） |
| Scene | `Scene/Hierarchy.h/.cpp` | `SDEngine::Scene::Parent`、`Children` | Q-ECS-05 の形: 親を指す `Parent` と、並び順を持つ子のリスト `Children`。`runtime_only` として登録し、型情報（`schema.json`）には出さない（親子と並び順は命令と全体送りで運ぶ。notes C §3.3）。`Scene::SetParent(child, parent, index)` は `Result<void, SceneError>`（親子が輪になるときは `SceneError::HierarchyCycle`）。`DestroyEntity` は子孫も消す（notes C §3.3 の `DestroyEntity`） |
| Scene | `Scene/LocalToWorld.h` | `SDEngine::Scene::LocalToWorld` | ワールド行列（`DirectX::XMFLOAT4X4`。行ベクトルの並び）。ランタイム専用のコンポーネント（Q-ECS-02。`runtime_only`） |
| Scene | `Scene/TransformSystem.h/.cpp` | `SDEngine::Scene::UpdateTransforms(Scene&)` | 親から順にワールド行列を計算する。子のワールド行列 = 子のローカル行列 × 親のワールド行列（行ベクトル）。根から深さ優先で、`Children` の順に回る。走査の作業用のスタックはメンバに持って使い回す（D-ENG-37） |

- システムとしての登録（Simulation の段階。D-ECS-06 の例）は、システムの自己登録（FR-ECS-03）で行う。動く時の区別は「常に」（停止中の編集も画面に出すため。D-ECS-09）。この要件では関数として作り、テストから直接呼ぶ。
- シーンのファイル（YAML。FR-ECS-06）では、親子を Transform のドキュメントの `m_Father` と `m_Children`（兄弟の並び順）で、`{fileID: <ID>}` で書く（D-ENG-59 (B)）。値は `{x: , y: , z: }`、回転は `{x: , y: , z: , w: }`（D-ENG-61 (1)）。
- 根のエンティティの並び順（Hierarchy の一番上の並び）も、兄弟の並び順として `Scene` が持つ（Hierarchy の並び順を保存するため。Q-ECS-05）。

### 手順

1. `Scene/TransformMath` に、Transform の計算に要る分（`ComposeLocalMatrix(scale, rotation, position)`、掛け算。逆行列は要らない）を DirectXMath で作る。DirectXMath のヘッダは Scene の `pch.h` に入れる。数学の型は新しく作らない（`Float3`、`Matrix4x4` は 02 の FR-RHI-06 が `Core/Math.h` に作る。値の型は ValueTypes.h の `Vector3`、`Quaternion`）。
2. `Transform`、`Parent`、`Children`、`LocalToWorld` を作り、`SetParent` と子孫の削除のテストを先に書く（下の 1、2）。`Parent`、`Children`、`LocalToWorld` は `runtime_only` で登録する。
3. `UpdateTransforms` を作り、ワールド行列のテストを通す（下の 3）。期待値は、テストの中で double で計算する（DirectXMath を使わない参照の式）。

### テストコード（`Tests/Runtime.Tests/Scene/`）

```cpp
// Scene/HierarchyTests.cpp
TEST_CASE("SetParent keeps the sibling order and rejects a cycle")
{
    SDEngine::Scene::Scene scene;
    auto root = *scene.CreateEntity(TestGuid(1));
    auto a = *scene.CreateEntity(TestGuid(2));
    auto b = *scene.CreateEntity(TestGuid(3));
    REQUIRE(scene.SetParent(a, root, 0).has_value());
    REQUIRE(scene.SetParent(b, root, 0).has_value());  // b を a の前に入れる
    CHECK(ChildGuids(scene, root) == std::vector{TestGuid(3), TestGuid(2)});

    const auto cycle = scene.SetParent(root, a, 0);
    REQUIRE_FALSE(cycle.has_value());
    CHECK(cycle.error() == SDEngine::Scene::SceneError::HierarchyCycle);
}

TEST_CASE("destroying a parent destroys its descendants and their GUIDs")
{
    // root - a - b を作り、root を消すと 3 つとも FindEntity で見つからない
}

TEST_CASE("Parent and Children are runtime only and are not written to the schema")
{
    for (const std::string_view name : {"Parent", "Children", "LocalToWorld"})
    {
        CAPTURE(name);
        const auto info = SDEngine::TypeRegistry::Get().FindComponent(name);
        REQUIRE(info.has_value());
        CHECK(info->get().runtime_only);   // FR-ECS-05 の ComponentTypeInfo のメンバ名
    }
}

// Scene/TransformSystemTests.cpp（受け入れ条件 1）
TEST_CASE("world matrices of a three level hierarchy match the double precision reference within 1e-5")
{
    SDEngine::Scene::Scene scene;
    // 位置は 10 m 以内。回転と拡大の値は、各段で違うものにする
    const std::array<TestTransform, 3> locals = {{
        {{1.0, 2.0, 3.0}, EulerDegreesZXY(0.0, 30.0, 0.0), {1.0, 1.0, 1.0}},
        {{-4.0, 0.5, 2.0}, EulerDegreesZXY(10.0, 0.0, 45.0), {2.0, 2.0, 2.0}},
        {{0.0, -3.0, 1.5}, EulerDegreesZXY(0.0, -60.0, 20.0), {0.5, 1.0, 1.5}},
    }};
    const auto entities = CreateChain(scene, locals);  // 0 が根、2 が孫

    SDEngine::Scene::UpdateTransforms(scene);

    std::array<std::array<double, 16>, 3> expected = ReferenceWorldMatrices(locals);  // double で S * R * T を親へ掛ける
    for (const auto& [index, entity] : std::views::enumerate(entities))
    {
        const auto& world = entity.Get<SDEngine::Scene::LocalToWorld>().matrix;
        CHECK(MaxAbsDifference(world, expected[static_cast<uint32_t>(index)]) <= 1e-5);
    }
}

TEST_CASE("moving a parent updates the world matrix of the child in the same update")
{
    // 親の位置を変えて UpdateTransforms を 1 回呼ぶと、子のワールド行列の移動成分が同じだけ動く
}
```

- `EulerDegreesZXY` は、Unity と同じ順（Z、X、Y の順に回す。02_規約 §3.1）で度からクォータニオンを作るテストの関数。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ワールド行列が ≤ 1e-5 | `TransformSystemTests`（入力の位置は 10 m 以内） | doctest の結果（`Build/test-log.txt`） |
| 親子と並び順の扱い | `HierarchyTests`（`runtime_only` の登録を含む） | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- DirectXMath の `XMMatrixAffineTransformation` などと、テストの double の参照の式で、クォータニオンの向き（左手系）が一致するか。食い違ったら、02_規約 §3.1 の向きを正にして、ラッパの側を直す。
- 数百エンティティ（Q-PLC-06）で `UpdateTransforms` がヒープを確保しないこと（NFR-11 のテストができたら、そこで確かめる）。

### 先に要るもの

- エンティティとコンポーネントの構造（FR-ECS-01）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）。どちらも同じまとまりで実装済み
- 02 の要件には頼らない。`Core/Math.h`（02 の glTF メッシュの簡易描画 FR-RHI-06 が作る）は使わず、作りもしない（2 つの worktree で同じ新しいファイルを作ると、マージでぶつかるため。D-ENV-15）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `Parent` と `Children` は型情報（`schema.json`）に出さない（`runtimeOnly` と同じ扱い）。シーンのファイル（YAML）では、Transform の `m_Father` と `m_Children` で書く（D-ENG-59 (B)）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 数学の型: `Core/Math.h` は 02 の FR-RHI-06 だけが作る。この要件は Scene の中の `TransformMath` で DirectXMath を直接使い、ワールド行列は `DirectX::XMFLOAT4X4` で持つ。Transform の値は ValueTypes.h の `Vector3` と `Quaternion` で持つ（`SDEngine::Float3` と `SDEngine::Quaternion` の 2 つ目は作らない）。`Matrix4x4` への移し替えは、描画データの取り出し（FR-ECS-04）で行う。
2. 親子が輪になる失敗 `SceneError::HierarchyCycle` は、ack の `rejected` の `HierarchyCycle` に対応する（FR-EDT-03、21 3.4 節。仮 ID D-EDT-24）。
3. テストの `runtimeOnly` は、実装済みのメンバ名 `runtime_only` にそろえた。
