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

    public bool IsMultiline => Field.Schema.Meta.Multiline;

    public void Commit(string value)
    {
        value ??= string.Empty;
        // WPF の TextBox は改行を \r\n で入れるが、データの改行は \n。
        CommitValue(JsonValue.Create(IsMultiline ? value.Replace("\r\n", "\n", StringComparison.Ordinal).Replace('\r', '\n') : value));
    }
}
