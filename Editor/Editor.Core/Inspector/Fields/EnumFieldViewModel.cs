using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// enum のフィールド。値は enum の名前（文字列）。選べる値は、型情報の <c>enums</c> の値の一覧（<see cref="Choices"/>）。
/// 型情報の全体を持たずに作ったとき（コンポーネント 1 つだけの型情報）は、一覧が空で、どの名前も確定できる。
/// </summary>
[PropertyDrawer("enum")]
public sealed class EnumFieldViewModel : FieldRowViewModel
{
    public EnumFieldViewModel(FieldViewModel field) : base(field)
    {
        var info = field.Schema.EnumName is { } name ? field.Owner.Document?.FindEnum(name) : null;
        Choices = info is null ? [] : [.. info.Values.Select(value => value.Name)];
        var labels = field.Schema.Meta.EnumLabels;
        Options = [.. Choices.Select((choice, index) => new EnumChoice(choice, index < labels.Count ? labels[index] : choice))];
    }

    /// <summary>選べる値（型情報の enum の値の名前。型情報の順）。</summary>
    public IReadOnlyList<string> Choices { get; }

    /// <summary>画面の選択肢（<see cref="Choices"/> と同じ順）。表示名が型情報に無ければ enum の名前を出す。</summary>
    public IReadOnlyList<EnumChoice> Options { get; }

    public string Value
    {
        get => JsonValues.GetString(Field.Value);
        set
        {
            // 画面の ComboBox は、選びなおしの途中に null を書くことがある。
            if (value is not null)
            {
                Commit(value);
            }
        }
    }

    /// <exception cref="ArgumentException"><paramref name="value"/> が enum の値に無いとき。</exception>
    public void Commit(string value)
    {
        if (Choices.Count > 0 && !Choices.Contains(value))
        {
            throw new ArgumentException($"{Name} の enum に無い値: {value}", nameof(value));
        }
        CommitValue(JsonValue.Create(value));
    }
}

/// <summary>enum の選択肢 1 つ。Name は保存する値、Label は画面に出す名前。</summary>
public sealed record EnumChoice(string Name, string Label)
{
    // UI Automation の項目名と、ComboBox の文字の検索に表示名を使わせる。
    public override string ToString() => Label;
}
