using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>Transform と Light の見出しの上の線が BorderColorBrush で太さ 1、名前が SemiBold、2 つのコンポーネントの間が 6px。</summary>
public sealed class ComponentHeaderSeparatorTests
{
    [Fact]
    public void HeadersHaveTopLineAndGap() => StaTest.Run(() =>
    {
        var resources = ThemeInputPartsTests.EnsureThemedApplication();
        var schema = SchemaDocument.Parse("""
            {
              "schemaHash": "fixture",
              "components": [
                { "category": "Test", "classId": 4, "formerNames": [], "serializedVersion": 1, "type": "Transform",
                  "fields": [ { "name": "value", "ftype": "float", "default": 0, "meta": {} } ] },
                { "category": "Test", "classId": 108, "formerNames": [], "serializedVersion": 1, "type": "Light",
                  "fields": [ { "name": "intensity", "ftype": "float", "default": 1, "meta": {} } ] }
              ],
              "enums": []
            }
            """);
        var first = new ComponentHeader { DataContext = InspectorViewModelBuilder.Build(schema, ComponentData.CreateDefault(schema, "Transform")) };
        var second = new ComponentHeader { DataContext = InspectorViewModelBuilder.Build(schema, ComponentData.CreateDefault(schema, "Light")) };
        // Inspector と同じく縦に並べる
        var panel = new StackPanel { Children = { first, second } };
        ThemeInputPartsTests.Host(panel, _ =>
        {
            foreach (var (header, type) in new[] { (first, "Transform"), (second, "Light") })
            {
                var line = HeaderBorder(header);
                Assert.Same(resources["BorderColorBrush"], line.BorderBrush);
                Assert.Equal(new Thickness(0, 1, 0, 0), line.BorderThickness);
                var name = Descendants<TextBlock>(header).Single(text => AutomationProperties.GetAutomationId(text) == $"Inspector.{type}.Header");
                Assert.Equal(FontWeights.SemiBold, name.FontWeight);
            }
            // 1 つ目の中身の下端から、2 つ目の見出しの上の線まで
            var firstBody = (FrameworkElement)first.Content;
            var firstBottom = firstBody.TranslatePoint(new Point(0, firstBody.ActualHeight), panel).Y;
            var secondTop = HeaderBorder(second).TranslatePoint(new Point(0, 0), panel).Y;
            Assert.Equal(6, secondTop - firstBottom, 3);
        });
    });

    private static Border HeaderBorder(ComponentHeader header) => Descendants<Border>(header).First(border => border.BorderThickness.Top > 0);

    private static IEnumerable<T> Descendants<T>(DependencyObject root) where T : DependencyObject
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is T match)
            {
                yield return match;
            }
            foreach (var inner in Descendants<T>(child))
            {
                yield return inner;
            }
        }
    }
}
