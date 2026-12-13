using System.Numerics;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>単位の回転の Transform を Inspector に出すと、Rotation の X、Y、Z の欄が「-0」でなく「0」。</summary>
public sealed class TransformZeroTextTests
{
    [Fact]
    public void IdentityRotationShowsZero() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var data = new ComponentData(TransformEditorViewModel.TypeName);
        new TransformView(data).LocalRotation = Quaternion.Identity;
        using var model = new TransformEditorViewModel(data, null);
        // TransformEditor は ResourceDictionary なので、表示する部品の辞書に足してテンプレートを引かせる
        var host = new ContentControl { Content = model.Rotation };
        host.Resources.MergedDictionaries.Add(new TransformEditor());
        ThemeInputPartsTests.Host(host, _ =>
        {
            var boxes = Descendants<TextBox>(host).ToList();
            Assert.Equal(3, boxes.Count);
            Assert.All(boxes, box => Assert.Equal("0", box.Text));
        });
    });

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
