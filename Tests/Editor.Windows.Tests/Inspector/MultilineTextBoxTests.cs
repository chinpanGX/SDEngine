using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Tests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>Text の <c>text</c> の欄だけが複数行になり、フォーカスが外れたときに 1 回だけ確定する。</summary>
public sealed class MultilineTextBoxTests
{
    private static SchemaDocument RealSchema => SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));

    [Fact]
    public void MultilineFieldHasTheDecidedShape() => StaTest.Run(() => HostField(RealSchema, "Text", "text", (_, box, _, _) =>
    {
        Assert.True(box.AcceptsReturn);
        Assert.Equal(TextWrapping.Wrap, box.TextWrapping);
        Assert.Equal(3, box.MinLines);
        Assert.Equal(10, box.MaxLines);
        Assert.Equal(ScrollBarVisibility.Auto, box.VerticalScrollBarVisibility);
    }));

    [Fact]
    public void OtherStringFieldsStaySingleLine() => StaTest.Run(() =>
    {
        var schema = SchemaDocument.Parse("""
            {
              "schemaHash": "fixture",
              "components": [
                { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "StringFixture",
                  "fields": [ { "name": "label", "ftype": "string", "default": "", "meta": {} } ] }
              ],
              "enums": []
            }
            """);
        HostField(schema, "StringFixture", "label", (_, box, _, _) =>
        {
            Assert.False(box.AcceptsReturn);
            Assert.Equal(TextWrapping.NoWrap, box.TextWrapping);
            Assert.Equal(1, box.MinLines);
        });
    });

    [Fact]
    public void LosingFocusCommitsTheNewlinesOnce() => StaTest.Run(() => HostField(RealSchema, "Text", "text", (host, box, value, undo) =>
    {
        var original = value();
        box.Focus();
        Assert.True(box.IsFocused);
        box.Text = "得点\r\n100";
        Assert.Equal(original, value());
        Assert.Equal(0, undo.UndoCount);

        host.Focus();

        Assert.False(box.IsFocused);
        Assert.Equal("得点\n100", value());
        Assert.Equal(1, undo.UndoCount);
    }));

    private static void HostField(
        SchemaDocument schema, string type, string field, Action<ContentControl, TextBox, Func<string>, UndoStack> check)
    {
        var scene = new SceneDocument();
        var data = ComponentData.CreateDefault(schema, type);
        var id = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [data]).Id;
        var undo = new UndoStack();
        using var model = InspectorViewModelBuilder.Build(schema, data, new ComponentEditContext(scene, id, undo, null, schema));
        // ビューの辞書は、テーマを読んだあとに作る
        ThemeInputPartsTests.EnsureThemedApplication();
        var host = new ContentControl { Content = model.Rows.OfType<StringFieldViewModel>().Single(row => row.Name == field) };
        host.Resources.MergedDictionaries.Add(new FieldTemplates());
        ThemeInputPartsTests.Host(host, _ =>
        {
            var box = Assert.Single(TextBoxes(host), item => AutomationProperties.GetAutomationId(item) == $"Inspector.{type}.{field}");
            check(host, box, () => scene.Find(id)!.FindComponent(type)!.Get(field)!.GetValue<string>(), undo);
        });
    }

    private static IEnumerable<TextBox> TextBoxes(DependencyObject root)
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(root); index++)
        {
            var child = VisualTreeHelper.GetChild(root, index);
            if (child is TextBox box)
            {
                yield return box;
            }
            foreach (var inner in TextBoxes(child))
            {
                yield return inner;
            }
        }
    }
}
