using System.Windows;

namespace SDEngine.Editor.Inspector.PhysicsMaterial;

/// <summary>Physics Material の Inspector の DataTemplate。編集と Undo は ViewModel が行う。</summary>
public partial class PhysicsMaterialInspectorView : ResourceDictionary
{
    public PhysicsMaterialInspectorView()
    {
        InitializeComponent();
    }
}
