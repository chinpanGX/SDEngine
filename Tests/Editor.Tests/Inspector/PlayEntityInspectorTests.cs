using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>再生中に選んだエンティティの Inspector。編集中のシーンは Cube（x = 5）。実行中だけのものは Spawned。</summary>
public sealed partial class PlayEntityInspectorTests
{
    private static readonly Lazy<SchemaDocument> Schema = new(SampleScenes.LoadSchema);

    private sealed class Rig
    {
        /// <param name="schema">null のときは、リポジトリの型情報。</param>
        /// <param name="profiles">Volume Profile の置き場。渡すと、Volume は手書きの Inspector になる。</param>
        /// <param name="earlyTimer">真のとき、編集のあとの待ちのタイマーを、期限より少し早く鳴らす。</param>
        public Rig(SchemaDocument? schema = null, SDEngine.Editor.Core.Assets.VolumeProfileStore? profiles = null, bool earlyTimer = false)
        {
            schema ??= Schema.Value;
            Cube = Edited.CreateEntity("Cube").Id;
            Edited.SetFields(Cube, "Transform", [("localPosition", new JsonArray(5, 0, 0))]);
            Edited.MarkSaved();
            Hierarchy = new PlayHierarchyStore(Edited, Selection, schema);
            // 窓と同じ順に作る。選択の変化を、Inspector より先に PlayEntityStore が受ける。
            Entities = new PlayEntityStore(Hierarchy, Edited, Selection, schema, Channel, earlyTimer ? new EarlyTimeProvider(Time) : Time, null);
            PlayValues.Connect(Entities);
            _ = new EditCommandBuilder(Edited, Channel);
            Inspector = new InspectorViewModel(Edited, Selection, Undo, schema, profiles: profiles, playValues: PlayValues, playEntity: Entities);
        }

        public SceneDocument Edited { get; } = new();

        public SelectionService Selection { get; } = new();

        public UndoStack Undo { get; } = new();

        public FakeRuntimeChannel Channel { get; } = new(connected: true);

        public TestTimeProvider Time { get; } = new();

        public PlayValueStore PlayValues { get; } = new();

        public PlayHierarchyStore Hierarchy { get; }

        public PlayEntityStore Entities { get; }

        public InspectorViewModel Inspector { get; }

        public EntityId Cube { get; }

        public EntityId Spawned { get; } = EntityId.NewId();

        /// <summary>Cube と Spawned（Transform と Light）の木を、reset で渡す。</summary>
        public void StartPlaying(params string[] spawnedTypes)
        {
            Hierarchy.Apply(Tree(reset: true, spawnedTypes.Length == 0 ? ["Transform", "Light"] : spawnedTypes));
        }

        public PlayHierarchy Tree(bool reset, IReadOnlyList<string> spawnedTypes)
        {
            return new PlayHierarchy
            {
                Reset = reset,
                Scenes = [new PlaySceneItem { Handle = 0, Name = "A", IsActive = true, IsLoaded = true }],
                Entities =
                [
                    new PlayEntityItem { Id = Cube.ToString(), Index = 0, Name = "Cube", Components = ["Transform"] },
                    new PlayEntityItem { Id = Spawned.ToString(), Index = 1, Name = "Spawned", Components = spawnedTypes },
                ],
            };
        }

        public void Select(EntityId id)
        {
            Selection.Set([id], id);
        }

        public T Field<T>(string typeName, string field)
            where T : SDEngine.Editor.Core.Inspector.Rows.FieldRowViewModel
        {
            return Inspector.Components.Single(component => component.TypeName == typeName).Field<T>(field);
        }

        public System.Numerics.Vector3 EditedPosition => new TransformView(Edited.Find(Cube)!.FindComponent("Transform")!).LocalPosition;

        public float EditedX => EditedPosition.X;
    }

    /// <summary>本物のタイマーと同じに、0.3 秒のタイマーを期限より少し早く鳴らす。時刻は、元のものと同じ。</summary>
    private sealed class EarlyTimeProvider(TestTimeProvider inner) : TimeProvider
    {
        public static readonly TimeSpan Early = TimeSpan.FromMilliseconds(11);

        public override long TimestampFrequency => inner.TimestampFrequency;

        public override DateTimeOffset GetUtcNow() => inner.GetUtcNow();

        public override long GetTimestamp() => inner.GetTimestamp();

        public override ITimer CreateTimer(TimerCallback callback, object? state, TimeSpan dueTime, TimeSpan period)
        {
            return new EarlyTimer(inner.CreateTimer(callback, state, dueTime, period));
        }

        private sealed class EarlyTimer(ITimer timer) : ITimer
        {
            public bool Change(TimeSpan dueTime, TimeSpan period)
            {
                return timer.Change(dueTime == PlayEntityStore.EditQuietTime ? dueTime - Early : dueTime, period);
            }

            public void Dispose() => timer.Dispose();

            public ValueTask DisposeAsync() => timer.DisposeAsync();
        }
    }

    private static JsonObject Json(ComponentData data)
    {
        return new JsonObject(data.Values.Select(pair => KeyValuePair.Create(pair.Key, pair.Value?.DeepClone())));
    }

    private static JsonObject Component(string typeName, params (string Field, JsonNode? Value)[] fields)
    {
        var data = ComponentData.CreateDefault(Schema.Value, typeName);
        foreach (var (field, value) in fields)
        {
            data.Set(field, value);
        }
        return Json(data);
    }

    /// <summary>name、位置 (x, 0, 0) の Transform と、extra のコンポーネントを持つ値。</summary>
    private static PlayEntityValues Values(EntityId id, string name, float x, params (string Type, JsonObject Values)[] extra)
    {
        var components = new JsonObject
        {
            ["EntityInfo"] = Component("EntityInfo", ("name", JsonValue.Create(name))),
            ["Transform"] = Component("Transform", ("localPosition", new JsonArray(x, 0, 0))),
        };
        foreach (var (type, values) in extra)
        {
            components[type] = values;
        }
        return new PlayEntityValues { Entity = id.ToString(), Components = components };
    }

    private static (string Type, JsonObject Values) Light(float intensity = 1f)
    {
        return ("Light", Component("Light", ("intensity", JsonValue.Create(intensity))));
    }

    private static JsonObject FieldsOf(BatchItem item)
    {
        return (JsonObject)item.Body!["fields"]!;
    }

    [Fact]
    public void Spawned_ShowsItsComponents()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        Assert.Null(rig.Inspector.Header);
        Assert.Empty(rig.Inspector.Components);

        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f, Light(2f)));

        Assert.Equal("Spawned", rig.Inspector.Header!.Name);
        Assert.Equal(["Transform", "Light"], rig.Inspector.Components.Select(component => component.TypeName));
        Assert.Equal(3f, rig.Inspector.Transform!.Position.X.Value);
        Assert.Equal(2f, rig.Field<FloatFieldViewModel>("Light", "intensity").Value);
        Assert.Empty(rig.Channel.SentEnvelopes);
    }

    [Theory]
    [InlineData("x")]
    [InlineData("intensity")]
    [InlineData("name")]
    [InlineData("active")]
    public void Spawned_EditSendsOneCommand(string what)
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f, Light()));
        var undoBefore = rig.Undo.UndoCount;

        switch (what)
        {
            case "x":
                rig.Inspector.Transform!.Position.X.Commit(12f);
                break;
            case "intensity":
                rig.Field<FloatFieldViewModel>("Light", "intensity").Commit(4f);
                break;
            case "name":
                rig.Inspector.Header!.Name = "Renamed";
                rig.Inspector.Header.CommitName();
                break;
            default:
                rig.Inspector.Header!.IsActive = false;
                break;
        }

        var edit = Assert.Single(rig.Channel.Sent<EditPlayEntity>());
        Assert.Single(rig.Channel.SentEnvelopes);
        var command = Assert.Single(edit.Commands);
        Assert.Equal(SetFields.MessageType, command.Type);
        Assert.Equal(rig.Spawned.ToString(), command.Body!["guid"]!.GetValue<string>());
        if (what == "x")
        {
            Assert.Equal(["localPosition.0"], FieldsOf(command).Select(pair => pair.Key));
        }
        Assert.False(rig.Edited.Contains(rig.Spawned));
        Assert.Equal(1, rig.Edited.EntityCount);
        Assert.False(rig.Edited.IsDirty);
        Assert.Equal(undoBefore, rig.Undo.UndoCount);
    }

    [Fact]
    public void Spawned_ArrivedValuesAreNotSentBack()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f, Light()));

        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 8f, Light(6f)));

        Assert.Equal(8f, rig.Inspector.Transform!.Position.X.Value);
        Assert.Equal(6f, rig.Field<FloatFieldViewModel>("Light", "intensity").Value);
        Assert.Empty(rig.Channel.SentEnvelopes);
    }

    [Fact]
    public void Spawned_StopClearsTheInspector()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f, Light()));
        rig.Inspector.Transform!.Position.X.Commit(12f);

        rig.Hierarchy.Clear();

        Assert.Null(rig.Entities.Target);
        Assert.Null(rig.Inspector.Header);
        Assert.Empty(rig.Inspector.Components);
        Assert.Equal(1, rig.Edited.EntityCount);
        Assert.Equal(5f, rig.EditedX);
        Assert.False(rig.Edited.IsDirty);
    }

    [Fact]
    public void Edited_ShowsRunningValues()
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "MeshFilter"));
        rig.Edited.SetFields(rig.Cube, "MeshFilter", [("mesh", JsonValue.Create("11111111-1111-1111-1111-111111111111"))]);
        rig.Edited.MarkSaved();
        rig.Channel.Clear();
        rig.StartPlaying();
        rig.Select(rig.Cube);
        var values = Values(rig.Cube, "Running", 1f, ("MeshFilter", Component("MeshFilter")));
        values.Components!["Transform"]!["localPosition"] = new JsonArray(1, 7, 3);
        values.Components["EntityInfo"]!["isActive"] = false;

        rig.Entities.Apply(values);

        Assert.Equal(1f, rig.Inspector.Transform!.Position.X.Value);
        Assert.Equal(7f, rig.Inspector.Transform.Position.Y.Value);
        Assert.Equal("Running", rig.Inspector.Header!.Name);
        Assert.False(rig.Inspector.Header.IsActive);
        // 外れた参照は、データの値で隠さない。
        Assert.Null(rig.Inspector.Components.Single(component => component.TypeName == "MeshFilter").Field("mesh").Value);
        Assert.Equal(5f, rig.EditedX);
        Assert.Equal("Cube", new EntityInfoView(rig.Edited.Find(rig.Cube)!.FindComponent("EntityInfo")!).Name);
        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Empty(rig.Channel.SentEnvelopes);
    }

    [Fact]
    public void Edited_EditWorksAsBefore()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Cube);
        var values = Values(rig.Cube, "Cube", 1f);
        values.Components!["Transform"]!["localPosition"] = new JsonArray(1, 7, 3);
        rig.Entities.Apply(values);

        rig.Inspector.Transform!.Position.X.Commit(2f);

        var sent = Assert.Single(rig.Channel.SentEnvelopes);
        Assert.Equal(SetFields.MessageType, sent.Type);
        Assert.Equal(["localPosition.0"], ((JsonObject)sent.Body!["fields"]!).Select(pair => pair.Key));
        Assert.Equal(new System.Numerics.Vector3(2f, 0f, 0f), rig.EditedPosition);
        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.Equal(2f, rig.Inspector.Transform.Position.X.Value);
        rig.Undo.Undo();
        Assert.Equal(5f, rig.EditedX);
    }

    [Fact]
    public void Edited_WithoutRunningValues_IsUnchanged()
    {
        var rig = new Rig();
        rig.Select(rig.Cube);

        rig.Inspector.Transform!.Position.X.Commit(2f);

        var sent = Assert.Single(rig.Channel.SentEnvelopes);
        Assert.Equal(SetFields.MessageType, sent.Type);
        Assert.Equal(["localPosition"], ((JsonObject)sent.Body!["fields"]!).Select(pair => pair.Key));
        Assert.Equal(1, rig.Undo.UndoCount);
    }

    [Fact]
    public void Edited_TypingTheStoredValue_IsSent()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Cube);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 1f));

        rig.Inspector.Transform!.Position.X.Commit(5f);

        Assert.Single(rig.Channel.SentEnvelopes);
    }

    [Fact]
    public void Edited_ComponentsFollowTheRuntime()
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "Camera"));
        rig.StartPlaying();
        rig.Select(rig.Cube);
        Assert.Equal(["Transform", "Camera"], rig.Inspector.Components.Select(component => component.TypeName));

        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light()));

        Assert.Equal(["Transform", "Light"], rig.Inspector.Components.Select(component => component.TypeName));
        rig.Channel.Clear();
        rig.Field<FloatFieldViewModel>("Light", "intensity").Commit(4f);
        Assert.Single(rig.Channel.Sent<EditPlayEntity>());
        Assert.Single(rig.Channel.SentEnvelopes);
        Assert.Null(rig.Edited.Find(rig.Cube)!.FindComponent("Light"));
        Assert.Equal(0, rig.Undo.UndoCount);
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void ArrivedValues_ReturnWhenNothingFollowsAnEdit(bool isSpawned)
    {
        var rig = new Rig();
        rig.StartPlaying();
        var id = isSpawned ? rig.Spawned : rig.Cube;
        rig.Select(id);
        rig.Entities.Apply(Values(id, "E", 1f));

        rig.Inspector.Transform!.Position.X.Commit(2f);
        rig.Time.Advance(TimeSpan.FromSeconds(0.29));
        Assert.Equal(2f, rig.Inspector.Transform.Position.X.Value);

        rig.Time.Advance(TimeSpan.FromSeconds(0.01));
        Assert.Equal(1f, rig.Inspector.Transform.Position.X.Value);
        Assert.Single(rig.Channel.SentEnvelopes);
        if (!isSpawned)
        {
            Assert.Equal(2f, rig.EditedX);
        }
    }

    [Fact]
    public void ArrivedValues_ReturnWhenTheTimerFiresEarly()
    {
        var rig = new Rig(earlyTimer: true);
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 1f));

        rig.Inspector.Transform!.Position.X.Commit(2f);
        rig.Time.Advance(PlayEntityStore.EditQuietTime - EarlyTimeProvider.Early);
        Assert.Equal(2f, rig.Inspector.Transform.Position.X.Value);

        // 早く鳴ったあとは、ランタイムから何も届かない。残りの時間が過ぎたら、控えが入る。
        rig.Time.Advance(EarlyTimeProvider.Early);
        Assert.Equal(1f, rig.Inspector.Transform.Position.X.Value);
    }

    [Fact]
    public void ArrivedValues_WaitAfterAnEdit()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 1f));

        rig.Inspector.Transform!.Position.X.Commit(2f);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 1.5f));
        Assert.Equal(2f, rig.Inspector.Transform.Position.X.Value);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 9f));
        Assert.Equal(2f, rig.Inspector.Transform.Position.X.Value);

        rig.Time.Advance(PlayEntityStore.EditQuietTime);
        Assert.Equal(9f, rig.Inspector.Transform.Position.X.Value);
        Assert.Single(rig.Channel.SentEnvelopes);
    }

    [Fact]
    public void ArrivedValues_WaitDuringADrag()
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "Light"));
        rig.StartPlaying();
        rig.Select(rig.Cube);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light()));
        var intensity = rig.Field<FloatFieldViewModel>("Light", "intensity");
        var undoBefore = rig.Undo.UndoCount;
        rig.Channel.Clear();

        intensity.BeginDrag();
        intensity.Drag(3f);
        for (var count = 1; count <= 10; ++count)
        {
            rig.Time.Advance(TimeSpan.FromSeconds(0.1));
            rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light(1f + (count * 0.01f))));
            Assert.Equal(3f, intensity.Value);
        }
        intensity.Drag(4f);
        intensity.EndDrag(commit: true);

        Assert.Equal(4f, intensity.Value);
        Assert.Equal(undoBefore + 1, rig.Undo.UndoCount);
        Assert.Equal(2, rig.Channel.SentEnvelopes.Count);
        Assert.All(rig.Channel.SentEnvelopes, sent => Assert.Equal(SetFields.MessageType, sent.Type));
    }

    [Theory]
    [InlineData("commit")]
    [InlineData("cancel")]
    [InlineData("rebuild")]
    public void ArrivedValues_ReturnAfterADragEnds(string how)
    {
        var rig = new Rig();
        rig.Edited.AddComponent(rig.Cube, ComponentData.CreateDefault(Schema.Value, "Light"));
        rig.StartPlaying();
        rig.Select(rig.Cube);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light()));
        var intensity = rig.Field<FloatFieldViewModel>("Light", "intensity");
        intensity.BeginDrag();
        intensity.Drag(3f);

        switch (how)
        {
            case "commit":
                intensity.EndDrag(commit: true);
                break;
            case "cancel":
                intensity.EndDrag(commit: false);
                break;
            default:
                // コンポーネントが増えると、欄が作り直される。ドラッグの終わりは来ない。
                rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light(), ("Camera", Component("Camera"))));
                Assert.NotSame(intensity, rig.Field<FloatFieldViewModel>("Light", "intensity"));
                // 欄が外れたときに、履歴のまとまりは閉じている。あとからドラッグの終わりが届いても、何も起きない。
                Assert.False(rig.Undo.IsTransactionOpen);
                intensity.EndDrag(commit: true);
                break;
        }
        Assert.False(rig.Undo.IsTransactionOpen);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light(9f), ("Camera", Component("Camera"))));
        rig.Time.Advance(PlayEntityStore.EditQuietTime);

        Assert.Equal(9f, rig.Field<FloatFieldViewModel>("Light", "intensity").Value);

        // 履歴が閉じているので、次の編集ができる。
        var undoBefore = rig.Undo.UndoCount;
        rig.Field<FloatFieldViewModel>("Light", "intensity").Commit(7f);
        Assert.Equal(undoBefore + 1, rig.Undo.UndoCount);
        Assert.Equal(7f, rig.Field<FloatFieldViewModel>("Light", "intensity").Value);
    }

    [Theory]
    [InlineData("reselect")]
    [InlineData("two")]
    [InlineData("stopped")]
    public void LateValuesOfAnotherEntity_AreDiscarded(string what)
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f));
        switch (what)
        {
            case "reselect":
                rig.Select(rig.Cube);
                break;
            case "two":
                rig.Selection.Set([rig.Cube, rig.Spawned], rig.Spawned);
                break;
            default:
                rig.Hierarchy.Clear();
                break;
        }

        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 9f));

        Assert.Null(rig.Entities.Target);
        if (what == "reselect")
        {
            Assert.Equal(5f, rig.Inspector.Transform!.Position.X.Value);
        }
    }

    [Fact]
    public void ValuesBeforeTheTree_AreShownWhenTheTreeArrives()
    {
        var rig = new Rig();
        rig.StartPlaying();
        var late = EntityId.NewId();
        rig.Select(late);
        rig.Entities.Apply(Values(late, "Late", 4f));
        Assert.Null(rig.Inspector.Header);

        rig.Hierarchy.Apply(new PlayHierarchy
        {
            Scenes = rig.Hierarchy.Scenes,
            Entities = [new PlayEntityItem { Id = late.ToString(), Index = 2, Name = "Late", Components = ["Transform"] }],
        });

        Assert.Equal("Late", rig.Inspector.Header!.Name);
        Assert.Equal(4f, rig.Inspector.Transform!.Position.X.Value);
    }

    [Fact]
    public void TheTree_DoesNotChangeTheTargetsComponents()
    {
        var rig = new Rig();
        rig.StartPlaying("Transform");
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f));

        rig.Hierarchy.Apply(rig.Tree(reset: false, ["Transform", "Camera"]));
        Assert.Equal(["Transform"], rig.Inspector.Components.Select(component => component.TypeName));

        var camera = ("Camera", Component("Camera", ("fieldOfView", JsonValue.Create(30f))));
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f, camera));
        Assert.Equal(30f, rig.Field<FloatFieldViewModel>("Camera", "fieldOfView").Value);

        rig.Hierarchy.Apply(rig.Tree(reset: true, ["Transform", "Camera"]));
        Assert.Equal(30f, rig.Field<FloatFieldViewModel>("Camera", "fieldOfView").Value);
        Assert.Equal(3f, rig.Inspector.Transform!.Position.X.Value);
        Assert.Empty(rig.Channel.SentEnvelopes);
    }

    [Fact]
    public void ValueChanges_DoNotRebuildTheRows()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 0f, Light()));
        var components = rig.Inspector.Components;
        var header = rig.Inspector.Header;

        for (var count = 1; count <= 10; ++count)
        {
            rig.Entities.Apply(Values(rig.Spawned, "Spawned", count, Light(count)));
        }

        Assert.Same(components, rig.Inspector.Components);
        Assert.Same(header, rig.Inspector.Header);
        Assert.Equal(10f, rig.Inspector.Transform!.Position.X.Value);
    }

    [Fact]
    public void AddComponent_DisablesTypesOfTheRunningEntity()
    {
        var rig = new Rig();
        rig.StartPlaying();
        rig.Select(rig.Cube);
        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f));
        using var add = rig.Inspector.CreateAddComponent()!;
        var light = add.AllItems.Single(item => item.TypeName == "Light");
        var renderer = add.AllItems.Single(item => item.TypeName == "MeshRenderer");
        Assert.True(add.AddCommand.CanExecute(light));

        rig.Entities.Apply(Values(rig.Cube, "Cube", 5f, Light()));

        Assert.True(light.IsAdded);
        Assert.False(add.AddCommand.CanExecute(light));
        add.AddCommand.Execute(light);
        Assert.Empty(rig.Channel.SentEnvelopes);

        add.AddCommand.Execute(renderer);
        var sent = Assert.Single(rig.Channel.SentEnvelopes);
        Assert.Equal(AddComponent.MessageType, sent.Type);
        Assert.Equal(1, rig.Undo.UndoCount);
    }

    [Fact]
    public void AddComponent_ToSpawned_SendsAnEdit()
    {
        var rig = new Rig();
        rig.StartPlaying("Transform");
        rig.Select(rig.Spawned);
        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f));
        Assert.True(rig.Inspector.CanAddComponent);
        using var add = rig.Inspector.CreateAddComponent()!;

        add.AddCommand.Execute(add.AllItems.Single(item => item.TypeName == "MeshRenderer"));

        var edit = Assert.Single(rig.Channel.Sent<EditPlayEntity>());
        Assert.Single(rig.Channel.SentEnvelopes);
        Assert.Equal(AddComponent.MessageType, Assert.Single(edit.Commands).Type);
        Assert.Equal(1, rig.Edited.EntityCount);
        Assert.False(rig.Edited.IsDirty);
        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Contains("MeshRenderer", rig.Inspector.Components.Select(component => component.TypeName));
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void SelectedEntityDisappears_ClearsTheInspector(bool isSpawned)
    {
        var rig = new Rig();
        rig.StartPlaying();
        var id = isSpawned ? rig.Spawned : rig.Cube;
        rig.Select(id);
        rig.Entities.Apply(Values(id, "E", 1f));

        rig.Hierarchy.Apply(new PlayHierarchy { Scenes = rig.Hierarchy.Scenes, Removed = [id.ToString()] });

        Assert.Empty(rig.Selection.Selected);
        Assert.Null(rig.Inspector.Header);
        Assert.Empty(rig.Inspector.Components);
        Assert.True(rig.Edited.Contains(rig.Cube));
    }

    [Fact]
    public void VolumeOfSpawned_DoesNotEditTheProfile()
    {
        var rig = new Rig();
        rig.StartPlaying("Transform", "Volume");
        rig.Select(rig.Spawned);

        rig.Entities.Apply(Values(rig.Spawned, "Spawned", 3f, ("Volume", Component("Volume"))));

        var volume = rig.Inspector.Components.Single(component => component.TypeName == "Volume");
        Assert.IsNotType<SDEngine.Editor.Core.Inspector.Volume.VolumeEditorViewModel>(volume.CustomEditor);
    }
}
