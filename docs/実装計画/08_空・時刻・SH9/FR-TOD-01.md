# FR-TOD-01 Time Of Day コンポーネント

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2、§4 の S-16、D-TOD-01、D-TOD-03、D-TOD-04、Q-TOD-05）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4（型情報の中身）、決定記録（D-ENG-59、D-ENG-61、D-ENG-62、D-TST-04）、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は 03 の作業の計画（`SDENGINE_COMPONENT`、`SDENGINE_FIELD`、`InspectorViewModelBuilder`、`TypeRegistry`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。
2. 保存 → 読み込みの往復（D-TST-04: シリアライズの往復は完全一致）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/TimeOfDay.h/.cpp` | `SDEngine::Scene::TimeOfDay` | データだけのコンポーネント（D-ECS-05）。`time`（float、0.0〜1.0。0.0 が 0 時、1.0 が 24 時。D-TOD-01。既定 0.5。決めたこと 5）、`day_length`（float、秒、既定 120。Q-TOD-05）、`sun_source`（Directional Light のエンティティ参照。既定は無参照）、`orbit_tilt`（float、度、0〜89、既定 35） |
| Scene | 同上 | `SDENGINE_COMPONENT(TimeOfDay, ...)`（FR-ECS-05 のマクロ） | クラス ID は Unity に無い型なので 114（D-ENG-59 (A)）。カテゴリは Rendering。メタ情報: `time` は `range`（0〜1。Inspector でスライダー）、`day_length` は `min`（1。決めたこと 4）と `unit`（sec）、`orbit_tilt` は `range`（0〜89）と `unit`（deg）、`sun_source` は `{"kind":"entity","requires":["Light"]}`（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §3.4）。型情報の名前は `time`、`dayLength`、`sunSource`、`orbitTilt`（`SDENGINE_FIELD` が camelCase にする） |
| Editor.Core | （作らない） | — | Inspector は型情報から組み立てる（FR-INS-03）。表示名は Nicify の規則（FR-INS-02）で Time、Day Length、Sun Source、Orbit Tilt になる（S-16）。停止中も時刻を動かせる（D-TOD-03）。動かしたときに空と影が変わるのは「時刻による太陽の向きの決定」（FR-TOD-02）と「太陽の向きへの空・影・環境光の追従」（FR-TOD-03） |
| Tests | `Tests/Editor.Tests/Inspector/TimeOfDayInspectorTests.cs` | — | 受け入れ条件 1: 4 つの欄の種類（0〜1 のスライダー、数値、参照、数値）、名前、並び、既定値、単位、停止中に時刻を変えられること |
| Tests | `Tests/Editor.Tests/Scene/TimeOfDaySerializationTests.cs` | — | 受け入れ条件 2: 保存 → 読み込みで完全一致 |
| Tests | `Tests/Runtime.Tests/Scene/TimeOfDayTests.cpp` | — | C++ の構造体の既定値と型情報の既定値の一致、YAML の往復（C++ 側）（FR-INS-03 の受け入れ条件の形） |
| テストシーン | `Tests/Scenes/time_of_day_basic.scene` | — | Directional Light と、Time Of Day を付けたエンティティ（Sun Source はその Light）（D-TST-09） |

- Time Of Day は Add Component の一覧に出る（FR-INS-04。カテゴリは Rendering）。シーンに 2 つ以上置くことは止めない（決めたことの 1）。

### 手順

0. 前の要件の形を確かめる: コンポーネントのファイルの置き場所（`Scene/` の直下。FR-TOON-05 の決めたこと 3）、`SDENGINE_FIELD` のメタの書き方（`range`、`min`、`unit`、エンティティ参照の `requires`）、エンティティ参照のフィールドの型。新しいコンポーネントは、今あるコンポーネントと同じ形にする。
1. `TimeOfDay` と登録を作る。C++ のテストを先に書く（下の 1）。
2. C# の Inspector のテストを書いて（下の 2）、型情報から組み立てた Inspector で通ることを確かめる。通らないとき（スライダーにならない、単位が出ないなど）は、FR-INS-03 の仕組みの不足として直す（Time Of Day 専用の画面は作らない）。
3. 保存 → 読み込みのテストを書いて通す（下の 3）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/TimeOfDayTests.cpp
TEST_CASE("TimeOfDay defaults match the registered type info")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("TimeOfDay");
    REQUIRE(info.has_value());
    const SDEngine::ComponentTypeInfo& type = info->get();
    CHECK(type.class_id == 114);
    REQUIRE(type.fields.size() == 4);
    CHECK(type.fields[0].name == "time");
    CHECK(type.fields[0].meta.range == SDEngine::FloatRange{0.0f, 1.0f});
    CHECK(type.fields[1].name == "dayLength");
    CHECK(type.fields[1].default_value == nlohmann::json(120.0f));
    CHECK(type.fields[1].meta.unit == "sec");
    CHECK(type.fields[2].name == "sunSource");
    CHECK(type.fields[3].name == "orbitTilt");
    CHECK(type.fields[3].default_value == nlohmann::json(35.0f));
    CHECK(type.fields[3].meta.range == SDEngine::FloatRange{0.0f, 89.0f});
    CHECK(type.fields[3].meta.unit == "deg");
}
```

```csharp
// Tests/Editor.Tests/Inspector/TimeOfDayInspectorTests.cs（受け入れ条件 1）
[Fact]
public void TimeOfDayInspectorShowsFourFieldsLikeS16()
{
    var scene = TestScenes.Load("Tests/Scenes/time_of_day_basic.scene");
    var component = InspectorViewModelBuilder.Build(scene, scene.FindEntity("Time Of Day"))
        .Components.Single(c => c.TypeName == "TimeOfDay");
    Assert.Equal(new[] { "Time", "Day Length", "Sun Source", "Orbit Tilt" }, component.Rows.Select(r => r.Label));
    Assert.IsType<SliderFieldViewModel>(component.Rows[0]);       // 0〜1 のスライダー
    Assert.Equal("sec", component.Rows[1].Unit);
    Assert.IsType<EntityReferenceFieldViewModel>(component.Rows[2]);
    Assert.Equal("deg", component.Rows[3].Unit);
}

[Fact]
public void TimeCanBeChangedWhileStopped()
{
    // 停止中（PlaybackViewModel が Stopped）にスライダーの値を 0.25 にすると、
    // エディタのデータが 0.25 になり、Undo のコマンドが 1 つ積まれ、ランタイムへの送信が 1 回ある
}
```

```csharp
// Tests/Editor.Tests/Scene/TimeOfDaySerializationTests.cs（受け入れ条件 2）
[Theory]
[InlineData(false)]   // 既定値
[InlineData(true)]    // すべての欄を変えた値（time 0.8125、dayLength 37.5、sunSource は Light、orbitTilt 12.25）
public void TimeOfDayRoundTripsExactly(bool changeAll)
{
    var scene = TestScenes.Load("Tests/Scenes/time_of_day_basic.scene");
    if (changeAll) { SetAllFields(scene); }
    var bytes = SceneFile.Serialize(scene);
    var reloaded = SceneFile.Deserialize(bytes);
    Assert.Equal(bytes, SceneFile.Serialize(reloaded));                       // バイト列まで一致
    Assert.Equal(TimeOfDayOf(scene), TimeOfDayOf(reloaded));
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 変えた値は、float で丸めが起きない値（2 進で割り切れる値）にする。
- 名前（`TestScenes.Load`、`SceneFile`、`SliderFieldViewModel` など）は、03 で作ったものに合わせる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `TimeOfDayInspectorTests`（xUnit） | `Build/test-log.txt` の xUnit の結果 |
| 2. 保存 → 読み込みの往復が完全一致 | `TimeOfDaySerializationTests`: 既定値と、すべての欄を変えた値の 2 通りで往復する | 同上 |
| （規約）既定値の一致 | `TimeOfDayTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- Inspector に S-16 の 4 行が出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 先に要るもの

- エンティティとコンポーネントの構造（FR-ECS-01）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）、エディタ側のデータ保持（FR-ECS-06）
- 型情報からの自動表示（FR-INS-03）、Add Component（FR-INS-04）
- シーンの保存と読み込み（FR-EDT-09）
- あとから足す機能のコンポーネント化（FR-ECS-07）の決まりに従う

### 実装で確かめること

- `time` の既定値（0.5）と Day Length の下限（1 秒）は、決めたこと 4、5 のとおり型情報とテストに入れる（既定値のテストと、1 未満を入れると 1 になるテスト）。
- エンティティ参照の `requires` が Light の Type（Directional）まで絞れるかを確かめる。絞れなければ、Directional でないときの扱いは FR-TOD-02 のシステムの警告（決めたことの 2）に任せる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Time Of Day が 1 つのシーンに 2 つ以上あるとき: 足すことは止めず、システムは最初の 1 つ（Hierarchy の順）だけを使い、Console に警告を 1 回出す。システムの側なので「時刻による太陽の向きの決定」（FR-TOD-02）で作る。
2. Sun Source が Directional Light 以外の Light を指したとき: システムは向きを変えず、Console に警告を 1 回出す（FR-TOD-02 で作る）。
3. 空と環境光が使う太陽は Lighting の Sun Source で、Time Of Day の `sun_source` は Time Of Day が回すライト（D-TOD-04）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: Day Length の `min` は 1 秒。Inspector で 1 未満を入れると 1 に丸める（`min` のメタ情報の働き）。ランタイムの FR-TOD-02 の割り算の前にも同じ下限で切る（シーンのファイルを手で書き換えたとき）。下限は `TimeOfDay::MIN_DAY_LENGTH` の 1 か所に置く。理由: 0 での割り算を 2 か所で防げ、値を変えるときも 1 か所で済む。
5. 決まっていた（根拠: 17_アニメーションと時刻 の S-16 の図。Day Length 120 と Orbit Tilt 35 も図の値が既定値になっている）: `time` の既定は 0.5（南中）。
