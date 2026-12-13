using System.IO;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>Material を指すアセット参照の欄の Open と選ぶボタンが、アイコンのフォントで幅 20、ツールチップ付き。</summary>
public sealed class AssetReferenceFieldButtonTests
{
    [Fact]
    public void PickAndOpenAreIconButtons() => StaTest.Run(() =>
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var root = Path.Combine(Path.GetTempPath(), "sdengine-refbutton-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(root, "Assets"));
        try
        {
            File.WriteAllText(Path.Combine(root, "Assets", "Floor.mat"), "x");
            var database = new AssetDatabase(root);
            database.Refresh();
            Assert.True(database.TryGetGuid("Assets/Floor.mat", out var guid));
            var schema = SchemaDocument.Parse("""
                {
                  "schemaHash": "fixture",
                  "components": [
                    { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "MeshRenderer",
                      "fields": [ { "name": "material", "ftype": "ref", "default": null, "meta": {}, "ref": { "kind": "asset", "assetType": "Material" } } ] }
                  ],
                  "enums": []
                }
                """);
            var scene = new SceneDocument();
            var data = ComponentData.CreateDefault(schema, "MeshRenderer");
            data.Set("material", new JsonObject { ["guid"] = guid.ToString(), ["fileID"] = 2100000L });
            var entity = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [data]);
            var catalog = new AssetReferenceCatalog(database, new PhysicalAssetFileSystem(root));
            using var component = InspectorViewModelBuilder.Build(schema, data,
                new ComponentEditContext(scene, entity.Id, new UndoStack(), null, schema, null, catalog, _ => { }));
            var model = component.Rows.OfType<AssetReferenceFieldViewModel>().Single();
            Assert.True(model.CanOpen);

            var field = new AssetReferenceField { DataContext = model };
            ThemeInputPartsTests.Host(field, _ =>
            {
                foreach (var suffix in new[] { ".Pick", ".Open" })
                {
                    var button = Descendants<Button>(field).Single(item => AutomationProperties.GetAutomationId(item) == model.AutomationId + suffix);
                    Assert.Equal(Visibility.Visible, button.Visibility);
                    Assert.Contains("Material Symbols Outlined", button.FontFamily.Source, StringComparison.Ordinal);
                    Assert.Equal(20, button.Width);
                    Assert.False(string.IsNullOrWhiteSpace(button.ToolTip as string));
                    // アイコンの字形が同梱のフォントにあること（無いと別のフォントの字で出る）
                    var text = Assert.IsType<string>(button.Content);
                    Assert.True(IconGlyphs().CharacterToGlyphMap.ContainsKey(text[0]));
                }
            });
        }
        finally
        {
            Directory.Delete(root, true);
        }
    });

    private static GlyphTypeface IconGlyphs()
    {
        var family = Fonts.GetFontFamilies(new Uri("pack://application:,,,/Editor;component/Fonts/"))
            .First(font => font.Source.EndsWith("#Material Symbols Outlined", StringComparison.Ordinal));
        Assert.True(family.GetTypefaces().First().TryGetGlyphTypeface(out var glyphs));
        return glyphs;
    }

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
