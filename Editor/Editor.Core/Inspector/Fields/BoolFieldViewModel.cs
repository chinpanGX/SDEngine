using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>bool のフィールド（チェックボックス）。</summary>
[PropertyDrawer("bool")]
public sealed class BoolFieldViewModel : FieldRowViewModel
{
    public BoolFieldViewModel(FieldViewModel field) : base(field)
    {
    }

    public bool Value
    {
        get => JsonValues.GetBool(Field.Value);
        set => Commit(value);
    }

    public void Commit(bool value)
    {
        CommitValue(JsonValue.Create(value));
    }
}
