using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// EntityInfo（名前、有効、Tag、Layer、Static）の手書きの型付きの窓口（D-ECS-08、20_ECS §3.3）。
/// 項目の名前は型情報の名前（C++ の EntityInfo のメンバ名の camelCase）。
/// </summary>
public sealed class EntityInfoView
{
    public const string TypeName = "EntityInfo";

    private readonly ComponentData _data;

    public EntityInfoView(ComponentData data)
    {
        if (data.TypeName != TypeName)
        {
            throw new ArgumentException($"{TypeName} でないコンポーネント: {data.TypeName}", nameof(data));
        }
        _data = data;
    }

    public string Name
    {
        get => ReadString("name");
        set => _data.Set("name", JsonValue.Create(value));
    }

    public bool IsActive
    {
        get => ReadBool("isActive", true);
        set => _data.Set("isActive", JsonValue.Create(value));
    }

    public string Tag
    {
        get => ReadString("tagString", "Untagged");
        set => _data.Set("tagString", JsonValue.Create(value));
    }

    public int Layer
    {
        get => SchemaValueCheck.TryGetNumber(_data.Get("layer"), out var number) ? (int)number : 0;
        set => _data.Set("layer", JsonValue.Create(value));
    }

    /// <summary>ファイルでは GameObject の m_StaticEditorFlags（入は全ビット、切は 0。D-ENG-62）。</summary>
    public bool IsStatic
    {
        get => ReadBool("staticEditorFlags", false);
        set => _data.Set("staticEditorFlags", JsonValue.Create(value));
    }

    private string ReadString(string field, string fallback = "")
    {
        return _data.Get(field) is JsonValue value && value.TryGetValue<string>(out var text) ? text : fallback;
    }

    private bool ReadBool(string field, bool fallback)
    {
        return _data.Get(field) is JsonValue value && value.TryGetValue<bool>(out var flag) ? flag : fallback;
    }
}
