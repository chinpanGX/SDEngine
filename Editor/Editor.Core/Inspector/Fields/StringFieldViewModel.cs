using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>文字列のフィールド。</summary>
[PropertyDrawer("string")]
public sealed class StringFieldViewModel : FieldRowViewModel
{
    public StringFieldViewModel(FieldViewModel field) : base(field)
    {
    }

    public string Value
    {
        get => JsonValues.GetString(Field.Value);
        set => Commit(value);
    }

    public void Commit(string value)
    {
        CommitValue(JsonValue.Create(value ?? string.Empty));
    }
}
