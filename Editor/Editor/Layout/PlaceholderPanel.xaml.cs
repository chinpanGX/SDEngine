using System.Windows.Automation;
using System.Windows.Controls;

namespace SDEngine.Editor.Layout;

/// <summary>中身がまだ無いパネルの入れ物（Game は FR-GV-01、Rendering Debugger は FR-DBG-01 など）。</summary>
public partial class PlaceholderPanel : UserControl
{
    /// <param name="panelId">パネルの ContentId（<see cref="SDEngine.Editor.Core.Layout.PanelIds"/>）。</param>
    public PlaceholderPanel(string panelId)
    {
        InitializeComponent();
        NameText.Text = panelId;
        AutomationProperties.SetAutomationId(this, $"Panel_{panelId}");
    }
}
