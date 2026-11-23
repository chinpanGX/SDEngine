using Xunit;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>FR-HIE-04: リネーム、複製、削除（Undo できる）。</summary>
public sealed class RenameDuplicateDeleteTests
{
    [Fact]
    public void RenameIsOneUndoAfterCommit()  // 1
    {
        var (document, ids) = TestScenes.Tree("Root(Cube)");
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, new SelectionService(), stack);
        var row = hierarchy.FindRow(ids["Cube"])!;
        row.BeginRename();
        row.EditingName = "Box";
        row.EditingName = "Box2";                    // 入力中は積まない
        Assert.Equal(0, stack.UndoCount);
        Assert.Equal("Cube", document.EntityInfo(ids["Cube"]).Name);
        row.CommitRename();
        Assert.Equal(1, stack.UndoCount);
        Assert.Equal("Box2", document.EntityInfo(ids["Cube"]).Name);
        Assert.False(row.IsEditing);
        stack.Undo();
        Assert.Equal("Cube", document.EntityInfo(ids["Cube"]).Name);
    }

    [Fact]
    public void DuplicateCopiesTheSubtreeWithNewIdsRightAfterTheOriginal()  // 2
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var stack = new UndoStack();
        stack.Execute(DuplicateEntitiesCommand.Create(document, [ids["A"]]));
        var children = document.Children(ids["Root"]);
        Assert.Equal(3, children.Count);
        Assert.Equal(ids["A"], children[0]);
        var copy = children[1];
        Assert.Equal(ids["B"], children[2]);
        Assert.NotEqual(ids["A"], copy);
        Assert.Equal("A (1)", document.EntityInfo(copy).Name);
        Assert.Single(document.Children(copy));      // A1 の写しを持つ
        Assert.NotEqual(ids["A1"], document.Children(copy)[0]);
        Assert.Equal("A1", document.EntityInfo(document.Children(copy)[0]).Name);
    }

    [Fact]
    public void UndoOfDuplicateRemovesAllCopies()  // 3
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var before = TestScenes.Write(document);
        var stack = new UndoStack();
        stack.Execute(DuplicateEntitiesCommand.Create(document, [ids["A"]]));
        var copies = document.Entities().Select(entity => entity.Id).Except(ids.Values).ToList();
        Assert.Equal(2, copies.Count);
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"]], document.Children(ids["Root"]));
        Assert.All(copies, copy => Assert.False(document.Contains(copy)));
        Assert.Equal(before, TestScenes.Write(document));

        stack.Redo();                                 // Redo は同じ GUID で作り直す
        Assert.All(copies, copy => Assert.True(document.Contains(copy)));
    }

    [Fact]
    public void UndoOfDeleteRestoresTheSameIdsAtTheSamePlace()  // 4
    {
        var (document, ids) = TestScenes.Tree("Root(A,B(B1),C)");
        var before = TestScenes.Write(document);
        var stack = new UndoStack();
        stack.Execute(DeleteEntitiesCommand.Create(document, [ids["B"]]));
        Assert.False(document.Contains(ids["B"]));
        Assert.False(document.Contains(ids["B1"]));
        stack.Undo();
        Assert.Equal(before, TestScenes.Write(document));   // GUID、親、並び、コンポーネントまで同じ
        stack.Redo();
        Assert.False(document.Contains(ids["B1"]));
    }

    [Fact]
    public void DeletingSeveralSelectedEntitiesIsOneUndo()  // 5
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var before = TestScenes.Write(document);
        var stack = new UndoStack();
        stack.Execute(DeleteEntitiesCommand.Create(document, [ids["A"], ids["C"]]));
        Assert.Equal(1, stack.UndoCount);
        Assert.Equal([ids["B"]], document.Children(ids["Root"]));
        stack.Undo();
        Assert.Equal(before, TestScenes.Write(document));
    }

    [Fact]
    public void DeletingAParentAndItsChildIsCountedOnceAndRestored()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var before = TestScenes.Write(document);
        var stack = new UndoStack();
        stack.Execute(DeleteEntitiesCommand.Create(document, [ids["A1"], ids["A"]]));
        Assert.Equal([ids["B"]], document.Children(ids["Root"]));
        stack.Undo();
        Assert.Equal(before, TestScenes.Write(document));
    }

    [Fact]
    public void EscapeCancelsTheRenameAndEmptyNameIsAccepted()  // 6
    {
        var (document, ids) = TestScenes.Tree("Root(Cube)");
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, new SelectionService(), stack);
        var row = hierarchy.FindRow(ids["Cube"])!;

        row.BeginRename();
        row.EditingName = "X";
        row.CancelRename();
        Assert.Equal("Cube", document.EntityInfo(ids["Cube"]).Name);
        Assert.Equal(0, stack.UndoCount);
        Assert.False(row.IsEditing);

        row.BeginRename();
        row.EditingName = "";
        row.CommitRename();
        Assert.Equal("", document.EntityInfo(ids["Cube"]).Name);
        Assert.Equal(1, stack.UndoCount);
    }

    [Fact]
    public void CommitWithoutChangeDoesNotPushUndo()
    {
        var (document, ids) = TestScenes.Tree("Root(Cube)");
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, new SelectionService(), stack);
        var row = hierarchy.FindRow(ids["Cube"])!;
        row.BeginRename();
        row.CommitRename();
        Assert.Equal(0, stack.UndoCount);
    }

    [Fact]
    public void OnlyOneRowIsEditedAtATime()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, new SelectionService(), stack);
        var first = hierarchy.FindRow(ids["A"])!;
        var second = hierarchy.FindRow(ids["B"])!;
        first.BeginRename();
        first.EditingName = "A2";
        second.BeginRename();                         // 先に入力中の行は確定する
        Assert.False(first.IsEditing);
        Assert.True(second.IsEditing);
        Assert.Equal("A2", document.EntityInfo(ids["A"]).Name);
        hierarchy.CommitEditing();
        Assert.False(second.IsEditing);
    }

    [Fact]
    public void DuplicateNumbersAvoidExistingSiblingNames()  // 7
    {
        var document = new SceneDocument();
        var cube = TestScenes.AddChild(document, null, "Cube");
        TestScenes.AddChild(document, null, "Cube (1)");
        var stack = new UndoStack();
        var command = DuplicateEntitiesCommand.Create(document, [cube]);
        stack.Execute(command);
        Assert.Equal("Cube (2)", document.EntityInfo(command.CopiedRoots[0]).Name);
    }

    [Fact]
    public void ReferencesInsideTheCopiedTreeAreRetargeted()  // 8
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var holder = new ComponentData("TestRefHolder");
        holder.Set("inside", new JsonObject { ["entity"] = ids["A1"].ToString() });
        holder.Set("outside", new JsonObject { ["entity"] = ids["B"].ToString() });
        holder.Set("list", new JsonArray(new JsonObject { ["entity"] = ids["A"].ToString() }));
        document.AddComponent(ids["A"], holder);

        var stack = new UndoStack();
        var command = DuplicateEntitiesCommand.Create(document, [ids["A"]]);
        stack.Execute(command);
        var copy = command.CopiedRoots[0];
        var copyChild = document.Children(copy)[0];
        var copied = document.Find(copy)!.FindComponent("TestRefHolder")!;
        Assert.Equal(copyChild.ToString(), (string?)copied.Get("inside")!["entity"]);
        Assert.Equal(ids["B"].ToString(), (string?)copied.Get("outside")!["entity"]);
        Assert.Equal(copy.ToString(), (string?)copied.Get("list")![0]!["entity"]);

        // 元の参照は変わらない。
        var original = document.Find(ids["A"])!.FindComponent("TestRefHolder")!;
        Assert.Equal(ids["A1"].ToString(), (string?)original.Get("inside")!["entity"]);
    }

    [Fact]
    public void DuplicateSelectsTheCopiesAndDeleteClearsTheSelection()  // 9
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new SelectionService();
        var stack = new UndoStack();
        selection.Set([ids["A"], ids["B"]], ids["B"]);

        var duplicate = new DuplicateCommand(document, selection, stack);
        Assert.True(duplicate.CanExecute(null));
        duplicate.Execute(null);
        Assert.Equal(1, stack.UndoCount);
        Assert.Equal(2, selection.Selected.Count);
        Assert.DoesNotContain(ids["A"], selection.Selected);
        Assert.DoesNotContain(ids["B"], selection.Selected);
        Assert.All(selection.Selected, id => Assert.True(document.Contains(id)));

        var delete = new DeleteCommand(document, selection, stack);
        delete.Execute(null);
        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
        Assert.False(delete.CanExecute(null));
        Assert.Equal(2, stack.UndoCount);
    }

    [Fact]
    public void RenameCommandStartsEditingThePrimaryRow()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new SelectionService();
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, selection, stack);
        var rename = hierarchy.Commands!.Rename;
        Assert.False(rename.CanExecute(null));
        selection.Set([ids["A"], ids["B"]], ids["B"]);
        Assert.True(rename.CanExecute(null));
        rename.Execute(null);
        Assert.True(hierarchy.FindRow(ids["B"])!.IsEditing);
        Assert.False(hierarchy.FindRow(ids["A"])!.IsEditing);
    }
}
