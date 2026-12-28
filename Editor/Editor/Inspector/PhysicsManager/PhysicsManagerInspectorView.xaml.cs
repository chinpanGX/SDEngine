using System.Windows;

namespace SDEngine.Editor.Inspector.PhysicsManager;

/// <summary>物理の設定の Inspector の DataTemplate。編集と Undo は ViewModel が行う。</summary>
public partial class PhysicsManagerInspectorView : ResourceDictionary
{
    public PhysicsManagerInspectorView()
    {
        InitializeComponent();
    }
}
