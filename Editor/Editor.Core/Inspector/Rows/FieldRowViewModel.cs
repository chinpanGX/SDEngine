using System.ComponentModel;

namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// 型によらない、フィールド 1 つの行。実装済みの <see cref="FieldViewModel"/>（sealed）を包み、
/// 名前、表示と有効を <see cref="Field"/> から読む。ラベルは <see cref="DisplayNames.Nicify"/> で作る。
/// </summary>
public sealed class FieldRowViewModel : InspectorRowViewModel
{
    public FieldRowViewModel(FieldViewModel field)
    {
        Field = field;
        Label = DisplayNames.Nicify(field.Name);
        field.PropertyChanged += OnFieldPropertyChanged;
    }

    public FieldViewModel Field { get; }

    public string Name => Field.Name;

    public override string Label { get; }

    public override bool IsVisible => Field.IsVisible;

    public bool IsEnabled => Field.IsEnabled;

    private void OnFieldPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(FieldViewModel.IsVisible) or nameof(FieldViewModel.IsEnabled) or nameof(FieldViewModel.Value))
        {
            OnPropertyChanged(e.PropertyName);
        }
    }
}
