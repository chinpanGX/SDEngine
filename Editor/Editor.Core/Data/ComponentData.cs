using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// コンポーネントの汎用の入れ物（D-ECS-08）: 型の名前と、項目名から値への表。
/// 値は型情報の既定値と同じ形の JsonNode で、コンポーネントごとの C# のクラスは作らない。
/// </summary>
public sealed class ComponentData
{
    private readonly Dictionary<string, JsonNode?> _values = [];

    public ComponentData(string typeName)
    {
        TypeName = typeName;
    }

    public string TypeName { get; }

    public IReadOnlyDictionary<string, JsonNode?> Values => _values;

    /// <summary>型情報の既定値で、全フィールドを埋める。</summary>
    /// <exception cref="KeyNotFoundException">型情報に無い型名のとき。</exception>
    public static ComponentData CreateDefault(SchemaDocument schema, string typeName)
    {
        var component = schema.FindComponent(typeName)
            ?? throw new KeyNotFoundException($"型情報に無いコンポーネント: {typeName}");
        var data = new ComponentData(typeName);
        foreach (var field in component.Fields)
        {
            // 既定値のノードは型情報が持っているので、共有しないよう複製して持つ。
            data._values[field.Name] = field.DefaultValue?.DeepClone();
        }
        return data;
    }

    /// <summary>無いフィールドは null。</summary>
    public JsonNode? Get(string field)
    {
        return _values.GetValueOrDefault(field);
    }

    public void Set(string field, JsonNode? value)
    {
        _values[field] = value;
    }
}
