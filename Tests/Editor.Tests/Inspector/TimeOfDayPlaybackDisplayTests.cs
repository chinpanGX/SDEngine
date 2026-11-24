using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-TOD-02: 再生中に Time Of Day が進めた Time を、Inspector は表示だけ上書きする（D-EDT-30）。
public class TimeOfDayPlaybackDisplayTests
{
    private static (SceneDocument Scene, EntityData Entity, UndoStack Undo, PlayValueStore Store, ComponentInspectorViewModel Component) Build()
    {
        var (scene, _, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Sun");
        scene.AddComponent(entity.Id, ComponentData.CreateDefault(schema, "TimeOfDay"));
        var data = scene.Find(entity.Id)!.FindComponent("TimeOfDay")!;
        var store = new PlayValueStore();
        var component = InspectorViewModelBuilder.Build(schema, data, new ComponentEditContext(scene, entity.Id, undo, null, PlayValues: store));
        return (scene, entity, undo, store, component);
    }

    private static PlayValues TimeMessage(EntityData entity, double time) => new()
    {
        Values = [new PlayValueEntry { Entity = entity.Id.ToString(), Component = "TimeOfDay", Field = "time", Value = JsonValue.Create(time) }],
    };

    [Fact]
    public void PlayValues_override_display_only_and_stop_restores_it()
    {
        var (scene, entity, undo, store, component) = Build();
        var time = component.Field<FloatFieldViewModel>("time");
        var stored = time.Value;

        store.Apply(TimeMessage(entity, 0.3));

        Assert.Equal(0.3f, time.Value, 1e-5f);
        Assert.Equal(0, undo.UndoCount);
        var data = scene.Find(entity.Id)!.FindComponent("TimeOfDay")!.Get("time")!;
        Assert.Equal(stored, (float)data.GetValue<double>(), 1e-5f);

        store.Clear();

        Assert.Equal(stored, time.Value);
    }

    [Fact]
    public void Display_override_raises_a_change_notification()
    {
        var (_, entity, _, store, component) = Build();
        var time = component.Field<FloatFieldViewModel>("time");
        var changed = 0;
        time.PropertyChanged += (_, _) => changed++;

        store.Apply(TimeMessage(entity, 0.7));

        Assert.True(changed > 0);
    }
}
