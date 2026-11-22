using System.ComponentModel;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// <c>meta.header</c> の見出しの行（Unity の Header と同じ）。<see cref="ComponentInspectorViewModel.Rows"/> の、
/// <c>header</c> を持つフィールドの行の前に入る。そのフィールドが条件付き表示（<c>visibleIf</c>）で隠れているときは、見出しも隠す。
/// </summary>
public sealed class HeaderRowViewModel : InspectorRowViewModel
{
    private readonly FieldViewModel _field;

    public HeaderRowViewModel(FieldViewModel field)
    {
        _field = field;
        Text = field.Schema.Meta.Header;
        field.PropertyChanged += OnFieldPropertyChanged;
    }

    public string Text { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.&lt;コンポーネントの型名&gt;.&lt;見出しの次のフィールド名&gt;.Heading</c>）。</summary>
    public string AutomationId => $"Inspector.{_field.Owner.TypeName}.{_field.Name}.Heading";

    public override string Label => Text;

    public override bool IsVisible => _field.IsVisible;

    private void OnFieldPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.IsVisible))
        {
            OnPropertyChanged(nameof(IsVisible));
        }
    }
}
