using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Inspector;

/// <summary>Inspector パネルの画面（FR-INS-01）。ViewModel は <see cref="InspectorPanelViewModel"/>（中身は InspectorViewModel）。</summary>
[EditorPanelView(typeof(InspectorPanelViewModel))]
public partial class InspectorPanel : UserControl
{
    public InspectorPanel()
    {
        InitializeComponent();
    }

    // 名前は Enter で確定する。フォーカスが外れたときの確定は結び付け（LostFocus）が行い、
    // Enter のあとに外れても、変わっていなければ確定しない（Undo は 1 回）。
    private void OnNameKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && sender is TextBox textBox)
        {
            BindingOperations.GetBindingExpression(textBox, TextBox.TextProperty)?.UpdateSource();
            e.Handled = true;
        }
    }
}