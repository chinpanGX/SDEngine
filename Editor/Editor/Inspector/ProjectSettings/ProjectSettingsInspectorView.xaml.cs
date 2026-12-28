using System.Windows;

namespace SDEngine.Editor.Inspector.ProjectSettings;

/// <summary>会社名、製品名、版の Inspector の DataTemplate。編集と Undo は ViewModel が行う。</summary>
public partial class ProjectSettingsInspectorView : ResourceDictionary
{
    public ProjectSettingsInspectorView()
    {
        InitializeComponent();
    }
}
