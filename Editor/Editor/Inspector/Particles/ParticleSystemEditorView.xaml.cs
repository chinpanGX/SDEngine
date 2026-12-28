using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector.Particles;

namespace SDEngine.Editor.Inspector.Particles;

/// <summary>Particle System の Inspector の行の DataTemplate の、イベントの処理。編集と Undo は ViewModel が行う。</summary>
public partial class ParticleSystemEditorView : ResourceDictionary
{
    public ParticleSystemEditorView()
    {
        InitializeComponent();
    }

    private void OnNumberKeyDown(object sender, KeyEventArgs e)
    {
        FieldTemplates.HandleNumberKey(sender, e);
    }

    private void OnModeClick(object sender, RoutedEventArgs e)
    {
        var button = (Button)sender;
        if (button.DataContext is not MinMaxRowViewModel row)
        {
            return;
        }
        var menu = new ContextMenu { PlacementTarget = button, Placement = PlacementMode.Bottom };
        foreach (var mode in row.Modes)
        {
            var item = new MenuItem { Header = mode.Label, IsChecked = mode.Name == row.Mode };
            AutomationProperties.SetAutomationId(item, "MinMaxMode_" + mode.Name);
            item.Click += (_, _) => row.Mode = mode.Name;
            menu.Items.Add(item);
        }
        menu.IsOpen = true;
    }
}
