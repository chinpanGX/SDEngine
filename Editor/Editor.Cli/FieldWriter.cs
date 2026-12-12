using System.Globalization;
using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Cli;

/// <summary>
/// <c>set-field</c> の値を型情報で検査し、Inspector と同じ書き込みの道（連動を含む）のコマンドにする。
/// 連動: Transform の localEulerAngles（度）は localRotation に、TimeOfDay の time と orbitTilt は太陽の回転も書く。
/// </summary>
public static class FieldWriter
{
    /// <summary>Inspector の回転の欄と同じ、度の [x,y,z] で回転を書く別名（型情報のフィールドではない）。</summary>
    public const string EulerAnglesField = "localEulerAngles";

    /// <summary>
    /// <paramref name="target"/>（<c>&lt;型&gt;.&lt;フィールド&gt;[.&lt;要素&gt;]</c>）に <paramref name="valueJson"/> を書くコマンドを作る。
    /// 無い型、無いフィールド、型に合わない値は <see cref="CliException"/>（シーンは変えない）。
    /// </summary>
    public static IUndoableCommand Build(SceneDocument scene, EntityId entity, SchemaDocument schema, string target, string valueJson)
    {
        var parts = target.Split('.');
        if (parts.Length is < 2 or > 3 || parts.Any(part => part.Length == 0))
        {
            throw new CliException($"<型>.<フィールド>[.<要素>] の形でない: {target}");
        }
        var (typeName, field) = (parts[0], parts[1]);
        int? index = null;
        if (parts.Length == 3)
        {
            index = int.TryParse(parts[2], NumberStyles.None, CultureInfo.InvariantCulture, out var number)
                ? number
                : throw new CliException($"要素は 0 以上の整数: {target}");
        }
        if (schema.FindComponent(typeName) is null)
        {
            throw new CliException($"型情報に無いコンポーネント: {typeName}");
        }
        var component = scene.Find(entity)!.FindComponent(typeName)
            ?? throw new CliException($"{typeName} が無い: {entity}");
        // JsonException は CliApp が終了コード 1 にする。
        var value = JsonNode.Parse(valueJson);

        if (typeName == TransformView.TypeName && field == EulerAnglesField)
        {
            return RotationFromEuler(scene, entity, target, index, value);
        }

        var whole = value;
        if (index is { } element)
        {
            if (component.Get(field) is not JsonArray current || element >= current.Count)
            {
                throw new CliException($"要素が無い: {target}");
            }
            var copy = current.DeepClone().AsArray();
            copy[element] = value?.DeepClone();
            whole = copy;
        }
        // 書いたあとのフィールドの値だけを持つ写しで検査する。
        var probe = new ComponentData(typeName);
        probe.Set(field, whole?.DeepClone());
        if (probe.Validate(schema) is [_, ..] problems)
        {
            throw new CliException(string.Join(" ", problems));
        }

        var path = string.Join('.', parts.Skip(1));
        var set = SetFieldsCommand.Create(scene, entity, typeName, (path, value));
        return typeName == TimeOfDaySunEdit.TypeName ? TimeOfDaySunEdit.Wrap(scene, entity, path, value, set) : set;
    }

    private static SetFieldsCommand RotationFromEuler(SceneDocument scene, EntityId entity, string target, int? index, JsonNode? value)
    {
        if (index is not null)
        {
            throw new CliException($"{EulerAnglesField} は [x,y,z] の全体で書く: {target}");
        }
        if (value is not JsonArray { Count: 3 } array
            || array.Any(item => item is not JsonValue number || !number.TryGetValue<double>(out var d) || !double.IsFinite(d)))
        {
            throw new CliException($"{EulerAnglesField} は数 3 つの配列（度）: {target}");
        }
        var degrees = new Vector3([.. array.Select(item => (float)item!.GetValue<double>())]);
        var rotation = EulerAngles.ToQuaternion(degrees);
        // 型情報の既定値（JSON を読んだ double）と同じ型にそろえる（Inspector の書き込みと同じ）。
        var written = new JsonArray([.. new[] { rotation.X, rotation.Y, rotation.Z, rotation.W }.Select(v => (JsonNode)JsonValue.Create((double)v))]);
        return SetFieldsCommand.Create(scene, entity, TransformView.TypeName, ("localRotation", written));
    }
}
