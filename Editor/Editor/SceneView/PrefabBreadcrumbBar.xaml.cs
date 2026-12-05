using System.Windows.Controls;

namespace SDEngine.Editor.SceneView;

/// <summary>Prefab Mode のパンくずリストと、Auto Save、Save。ViewModel は <see cref="Core.Prefab.PrefabStage"/>。</summary>
public partial class PrefabBreadcrumbBar : UserControl
{
    public PrefabBreadcrumbBar()
    {
        InitializeComponent();
    }
}
