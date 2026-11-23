using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Time Of Day の time と orbitTilt を変えるとき、Sun Source の Directional Light の回転も同じ Undo の項目で書く（FR-TOD-02）。
/// 停止中に、ドキュメントから決まるワールドの値を書くのはエディタのコマンドだけなので（21_通信と同期 3.4 節）、ランタイムと同じ式
/// （<see cref="SunLightRotation"/>）でここで計算する。再生中はランタイムが進めて書く。
/// </summary>
internal static class TimeOfDaySunEdit
{
    public const string TypeName = "TimeOfDay";

    /// <summary>time か orbitTilt の変更なら、Sun Source の回転を書く分も入れた 1 つのコマンドにする。それ以外は <paramref name="set"/> のまま。</summary>
    public static IUndoableCommand Wrap(SceneDocument scene, EntityId entity, string fieldPath, JsonNode? value, SetFieldsCommand set)
    {
        if (fieldPath is not ("time" or "orbitTilt") || scene.Find(entity)?.FindComponent(TypeName) is not { } clock)
        {
            return set;
        }
        if (clock.Get("sunSource") is not JsonObject { } source
            || source["entity"] is not JsonValue text || !text.TryGetValue<string>(out var guid)
            || !EntityId.TryParse(guid, out var lightId)
            || scene.Find(lightId) is not { } light
            || light.FindComponent(TransformView.TypeName) is not { } transform
            || light.FindComponent("Light")?.Get("type") is not { } type || type.ToString() is not ("1" or "Directional"))
        {
            return set;
        }
        var time = Number(fieldPath == "time" ? value : clock.Get("time"));
        var tilt = Number(fieldPath == "orbitTilt" ? value : clock.Get("orbitTilt"));
        if (time is null || tilt is null)
        {
            return set;
        }
        var rotation = SunLightRotation.LocalRotation((float)time, (float)tilt, ParentWorldRotation(scene, light));
        var write = SetFieldsCommand.Create(scene, lightId, TransformView.TypeName,
            ("localRotation", JsonVectors.Write(rotation.X, rotation.Y, rotation.Z, rotation.W)));
        return new CompositeCommand(set.Name, [set, write]);
    }

    private static double? Number(JsonNode? node)
    {
        return SchemaValueCheck.TryGetNumber(node, out var number) ? number : null;
    }

    private static Quaternion ParentWorldRotation(SceneDocument scene, EntityData entity)
    {
        var accumulated = Quaternion.Identity;
        var current = entity;
        while (current.Parent is { } parentId && scene.Find(parentId) is { } parent)
        {
            if (parent.FindComponent(TransformView.TypeName) is { } transform)
            {
                // ランタイムは XMQuaternionMultiply(accumulated, 親のローカル)。Concatenate は引数が逆の順。
                accumulated = Quaternion.Concatenate(new TransformView(transform).LocalRotation, accumulated);
            }
            current = parent;
        }
        return accumulated;
    }
}
