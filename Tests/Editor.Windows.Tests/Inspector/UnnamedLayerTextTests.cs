using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>名前の無いレイヤーのエンティティを選ぶと、ヘッダの Layer の欄に番号が出る。</summary>
public sealed class UnnamedLayerTextTests
{
    [Fact]
    public void UnnamedLayerShowsItsNumber() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), null);
        var scene = new SceneDocument();
        var info = ComponentData.CreateDefault(schema, EntityInfoView.TypeName);
        info.Set("layer", JsonValue.Create(6));
        var entity = scene.CreateEntity(EntityId.NewId(), null, 0, [info, ComponentData.CreateDefault(schema, "Transform")]);
        var selection = new SelectionService();
        using var inspector = new InspectorViewModel(scene, selection, new UndoStack(), schema);
        selection.Set([entity.Id], entity.Id);
        var panel = new InspectorPanel { DataContext = new InspectorPanelViewModel(inspector) };

        ThemeInputPartsTests.Host(panel, window =>
        {
            var number = Find<TextBlock>(panel, "Inspector_LayerNumber");
            Assert.Equal("Layer 6", number.Text);
            Assert.True(number.IsVisible);

            var header = inspector.Header!;
            header.Layer = header.LayerChoices[0];
            window.UpdateLayout();

            Assert.Same(header, inspector.Header);
            Assert.False(number.IsVisible);
            Assert.Equal(new LayerOption(0, "Default"), Find<ComboBox>(panel, "Inspector_Layer").SelectedItem);
        });
    });

    private static T Find<T>(DependencyObject root, string automationId) where T : DependencyObject
    {
        var nodes = new Queue<DependencyObject>([root]);
        while (nodes.TryDequeue(out var node))
        {
            if (node is T match && AutomationProperties.GetAutomationId(match) == automationId)
            {
                return match;
            }
            for (var index = 0; index < VisualTreeHelper.GetChildrenCount(node); index++)
            {
                nodes.Enqueue(VisualTreeHelper.GetChild(node, index));
            }
        }
        throw new InvalidOperationException($"AutomationId {automationId} が見つからない");
    }
}
