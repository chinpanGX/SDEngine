using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace SDEngine.Editor.Inspector;

/// <summary>Transform の行（Position、Rotation、Scale）の DataTemplate の、イベントの処理。値の確定と Undo は ViewModel が行う。</summary>
public partial class TransformEditor : ResourceDictionary
{
    public TransformEditor()
    {
        InitializeComponent();
    }

    // Enter で確定する（フォーカスが外れたときの確定は、結び付け（LostFocus）が行う）。
    private void OnAxisKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && sender is TextBox box)
        {
            box.GetBindingExpression(TextBox.TextProperty)?.UpdateSource();
            e.Handled = true;
        }
    }
}
