using System.Windows;

namespace SDEngine.Editor.Inspector.InputManager;

/// <summary>入力の設定の Inspector の DataTemplate。編集と Undo は ViewModel が行う。</summary>
public partial class InputManagerInspectorView : ResourceDictionary
{
    public InputManagerInspectorView()
    {
        InitializeComponent();
    }
}
