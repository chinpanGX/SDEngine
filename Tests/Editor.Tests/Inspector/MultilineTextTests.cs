using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Text の <c>text</c> の複数行の欄: 改行を <c>\n</c> にそろえて確定し、保存しても残る。</summary>
public sealed class MultilineTextTests
{
    private const string Typed = "得点\r\n100\r\n";
    private const string Stored = "得点\n100\n";
    private static readonly SchemaDocument Schema = SampleScenes.LoadSchema();

    private static EntityId AddText(SceneDocument document, EntityId? parent = null)
    {
        return document.CreateEntity(EntityId.NewId(), parent, int.MaxValue, EntityTemplates.Get("Text").Build(Schema)).Id;
    }

    private static ComponentInspectorViewModel Inspect(SceneDocument document, EntityId id, UndoStack undo)
    {
        return InspectorViewModelBuilder.Build(Schema, document.Find(id)!.FindComponent("Text")!, new ComponentEditContext(document, id, undo, null, Schema));
    }

    private static StringFieldViewModel TextRow(ComponentInspectorViewModel editor) => editor.Rows.OfType<StringFieldViewModel>().Single(row => row.Name == "text");

    private static string TextOf(EntityData entity) => entity.FindComponent("Text")!.Get("text")!.GetValue<string>();

    [Fact]
    public void OnlyTheTextFieldOfTextIsMultiline()
    {
        var multiline = Schema.Components.SelectMany(component => component.Fields, (component, field) => (component, field))
            .Where(pair => pair.field.Meta.Multiline).Select(pair => pair.component.TypeName + "." + pair.field.Name);
        Assert.Equal("Text.text", Assert.Single(multiline));
    }

    [Fact]
    public void EditedNewlinesSurviveSaveAndLoad()
    {
        var document = new SceneDocument();
        var undo = new UndoStack();
        var id = AddText(document);
        using var editor = Inspect(document, id, undo);

        TextRow(editor).Commit(Typed);

        Assert.Equal(Stored, TextOf(document.Find(id)!));
        Assert.Equal(1, undo.UndoCount);
        Assert.Equal(Stored, TextOf(SceneYaml.Read(SceneYaml.Write(document, Schema), Schema).Single()));
        undo.Undo();
        Assert.Equal("New Text", TextOf(document.Find(id)!));
    }

    [Fact]
    public void EditedNewlinesSurviveInAPrefab()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var path = context.PathOfGuid(context.Instance("Box").SourcePrefab)!;
        Assert.True(context.Stage.Open(path));
        var id = AddText(context.Scene, context.Entity("Box").Id);
        using var editor = Inspect(context.Scene, id, context.Undo);

        TextRow(editor).Commit(Typed);

        Assert.Equal(Stored, TextOf(context.ReadPrefab(path).Entities.Single(entity => entity.FindComponent("Text") is not null)));
        Assert.Empty(context.Warnings);
    }

    [Fact]
    public void CommittingTheSameTextAddsNoUndo()
    {
        var document = new SceneDocument();
        var undo = new UndoStack();
        using var editor = Inspect(document, AddText(document), undo);
        TextRow(editor).Commit("a\nb");
        var count = undo.UndoCount;

        TextRow(editor).Commit("a\r\nb");

        Assert.Equal(count, undo.UndoCount);
    }
}
