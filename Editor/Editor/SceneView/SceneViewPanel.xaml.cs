using System.Windows;
using System.Windows.Controls;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.SceneView;

/// <summary>Scene View パネルの画面。ViewModel は <see cref="SceneViewViewModel"/>。</summary>
[EditorPanelView(typeof(SceneViewViewModel))]
public partial class SceneViewPanel : UserControl
{
    public SceneViewPanel()
    {
        InitializeComponent();
        DataContextChanged += OnDataContextChanged;
    }

    private void OnDataContextChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        // 入れ物のウィンドウは、画面が表示されたときに作る。そのときまでに、ViewModel を渡しておく。
        Host.ViewModel = e.NewValue as SceneViewViewModel;
        PreviewOverlay.ViewDataContext = (e.NewValue as SceneViewViewModel)?.ParticlePreview;
    }
}
