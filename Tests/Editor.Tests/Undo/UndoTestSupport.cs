using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo;

internal static class TestScenes
{
    public static readonly EntityId Cube = EntityId.Parse("000000000000000000000000000000c1");

    /// <summary>Transform（位置 0,0,0）を持つエンティティ 1 つのシーン。</summary>
    public static (SceneDocument Document, EntityId Entity) OneEntity()
    {
        var schema = SampleScenes.LoadSchema();
        var document = new SceneDocument();
        document.CreateEntity(Cube, null, 0, [SampleScenes.Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1])]);
        return (document, Cube);
    }

    public static JsonNode Vec3(double x, double y, double z)
    {
        return new JsonArray(x, y, z);
    }

    public static double[] Position(SceneDocument document, EntityId entity)
    {
        var array = (JsonArray)document.Find(entity)!.FindComponent("Transform")!.Get("localPosition")!;
        return [.. array.Select(node => node!.GetValue<double>())];
    }
}

/// <summary>Do と Undo の呼ばれた順を記録するコマンド。</summary>
internal sealed class RecordingCommand(List<string> log, string label) : IUndoableCommand
{
    public string Name => label;

    public void Do() => log.Add($"do {label}");

    public void Undo() => log.Add($"undo {label}");
}

internal sealed class CountingCommand : IUndoableCommand
{
    public string Name => "Count";

    public int DoCount { get; private set; }

    public int UndoCount { get; private set; }

    public void Do() => ++DoCount;

    public void Undo() => ++UndoCount;
}

internal sealed class FakeCommitter(Action onCommit) : IPendingInputCommitter
{
    public void Commit() => onCommit();
}
