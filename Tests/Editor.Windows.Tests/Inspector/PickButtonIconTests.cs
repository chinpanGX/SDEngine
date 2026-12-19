using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Inspector.Material;
using SDEngine.Editor.Inspector.RenderPipeline;
using SDEngine.Editor.Inspector.Volume;
using SDEngine.Editor.Tests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Inspector;

/// <summary>Inspector の参照を選ぶボタンが、アイコンのフォントで幅 20、ツールチップ付き。押すと入力中の欄が確定する。</summary>
public sealed class PickButtonIconTests
{
    [Fact]
    public void LitTextureRow() => StaTest.Run(() =>
    {
        using var model = new LitMaterialInspectorViewModel(MaterialDocument.CreateLit("Floor_Lit"), new UndoStack());
        AssertIcon(OcclusionRow(model), () => new LitMaterialInspectorView(), "Inspector.Material.OcclusionMap.Pick", "Select Asset");
    });

    [Fact]
    public void MToonTextureRow() => StaTest.Run(() =>
    {
        var missing = Path.Combine(Path.GetTempPath(), "sdengine-pick-" + Guid.NewGuid().ToString("N") + ".vrm");
        using var model = new MToonMaterialInspectorViewModel(new VrmMaterialOverrides(missing), 0, new UndoStack());
        var row = model.Sections.SelectMany(section => section.Rows).OfType<MToonTextRowViewModel>().Single(item => item.Id == "NormalMap");
        AssertIcon(row, () => new MToonMaterialInspectorView(), "Inspector.MToon.NormalMap.Pick", "Select Asset");
    });

    [Fact]
    public void RenderPipelineReferenceRow() => StaTest.Run(() =>
    {
        using var model = new RenderPipelineAssetInspectorViewModel(new RenderPipelineAssetDocument(), new UndoStack());
        AssertIcon(model.Rows.OfType<RenderPipelineAssetReferenceRow>().Single(), () => new RenderPipelineAssetInspectorView(),
            "Inspector.RenderPipelineAsset.Default Volume Profile.Pick", "Select Asset");
    });

    [Fact]
    public void VolumeProfileRow() => StaTest.Run(() =>
    {
        var schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));
        var scene = new SceneDocument();
        var data = ComponentData.CreateDefault(schema, "Volume");
        var entity = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [data]);
        var context = new ComponentEditContext(scene, entity.Id, new UndoStack(), null, schema, new VolumeProfileStore(schema, Path.GetTempPath()));
        using var model = new VolumeEditorViewModel(data, context);
        AssertIcon(model.Profile, () => new VolumeEditorView(), "Inspector.Volume.profile.Pick", "Select Asset");
    });

    [Fact]
    public void EntityReferenceRow() => StaTest.Run(() =>
    {
        var schema = SchemaDocument.Parse("""
            {
              "schemaHash": "fixture",
              "components": [
                { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "PickFixture",
                  "fields": [ { "name": "target", "ftype": "ref", "default": null, "meta": {}, "ref": { "kind": "entity", "requires": [] } } ] }
              ],
              "enums": []
            }
            """);
        var scene = new SceneDocument();
        var data = ComponentData.CreateDefault(schema, "PickFixture");
        var entity = scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [data]);
        using var model = InspectorViewModelBuilder.Build(schema, data, new ComponentEditContext(scene, entity.Id, new UndoStack(), null, schema));
        AssertIcon(model.Rows.OfType<EntityReferenceFieldViewModel>().Single(), () => new FieldTemplates(), "Inspector.PickFixture.target.Pick", "Select");
    });

    // ボタンを押すとフォーカスが移り、入力中の数値が確定する
    [Fact]
    public void PickButtonTakesFocusAndCommitsTheScalar() => StaTest.Run(() =>
    {
        using var model = new LitMaterialInspectorViewModel(MaterialDocument.CreateLit("Floor_Lit"), new UndoStack());
        var row = OcclusionRow(model);
        Assert.Equal(1f, row.Scalar);
        HostRow(row, () => new LitMaterialInspectorView(), host =>
        {
            var box = ById<TextBox>(host, "Inspector.Material.OcclusionMap.Scalar");
            box.Focus();
            Assert.True(box.IsFocused);
            box.Text = "0.25";
            Assert.Equal(1f, row.Scalar);
            var button = ById<Button>(host, "Inspector.Material.OcclusionMap.Pick");
            button.Focus();
            Assert.True(button.IsFocused);
            Assert.Equal(0.25f, row.Scalar);
        });
    });

    [Fact]
    public void InspectorXamlHasNoDotsButton()
    {
        var files = Directory.GetFiles(Path.Combine(RepoFile.Root, "Editor", "Editor", "Inspector"), "*.xaml", SearchOption.AllDirectories);
        // 探す場所を間違えて 0 件で通らないように、サブフォルダのファイルがあることも見る
        Assert.Contains(files, path => Path.GetFileName(path) == "LitMaterialInspectorView.xaml");
        Assert.DoesNotContain(files, path => File.ReadAllText(path).Contains("Content=\"...\"", StringComparison.Ordinal));
    }

    private static MaterialTextureRowViewModel OcclusionRow(LitMaterialInspectorViewModel model) =>
        model.Sections.SelectMany(section => section.Rows).OfType<MaterialTextureRowViewModel>().Single(row => row.Id == "OcclusionMap");

    private static void AssertIcon(object row, Func<ResourceDictionary> view, string automationId, string toolTip) => HostRow(row, view, host =>
    {
        var button = ById<Button>(host, automationId);
        Assert.Equal("\uE5D3", button.Content);
        Assert.Equal(Visibility.Visible, button.Visibility);
        Assert.Contains("Material Symbols Outlined", button.FontFamily.Source, StringComparison.Ordinal);
        // WPF は、フォントが見つからなくても例外を出さず、別のフォントで描く。ボタンのフォントそのものから字形を引く
        Assert.True(button.FontFamily.GetTypefaces().First().TryGetGlyphTypeface(out var glyphs));
        Assert.Contains("Material Symbols Outlined", glyphs.FamilyNames.Values);
        Assert.True(glyphs.CharacterToGlyphMap.ContainsKey(0xE5D3));
        Assert.Equal(20, button.Width);
        Assert.Equal(toolTip, button.ToolTip);
        Assert.True(button.Focusable);
    });

    // ビューの辞書は、テーマを読んだあとに作る
    private static void HostRow(object row, Func<ResourceDictionary> view, Action<ContentControl> check)
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var host = new ContentControl { Content = row };
        host.Resources.MergedDictionaries.Add(view());
        ThemeInputPartsTests.Host(host, _ => check(host));
    }

    private static T ById<T>(DependencyObject root, string automationId) where T : DependencyObject =>
        Descendants<T>(root).Single(item => AutomationProperties.GetAutomationId(item) == automationId);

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
