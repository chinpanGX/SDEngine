using System.Windows.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// 今の選択（<see cref="SelectionService"/>）に対して動く、Hierarchy の <see cref="ICommand"/> の土台（FR-HIE-04）。
/// 選択が変わったら <see cref="CanExecuteChanged"/> を出す。Edit メニュー、右クリックのメニュー、ショートカット（FR-EDT-07）が同じものを呼ぶ。
/// </summary>
public abstract class SelectionCommand : ICommand
{
    protected SelectionCommand(SelectionService selection)
    {
        ArgumentNullException.ThrowIfNull(selection);
        Selection = selection;
        selection.Changed += (_, _) => CanExecuteChanged?.Invoke(this, EventArgs.Empty);
    }

    public event EventHandler? CanExecuteChanged;

    protected SelectionService Selection { get; }

    public virtual bool CanExecute(object? parameter)
    {
        return Selection.Selected.Count > 0;
    }

    public void Execute(object? parameter)
    {
        if (CanExecute(parameter))
        {
            Run();
        }
    }

    protected abstract void Run();
}

/// <summary>F2・行のダブルクリック。主の選択の行の名前を、行の中で入力できるようにする。</summary>
public sealed class RenameCommand : SelectionCommand
{
    private readonly HierarchyViewModel _hierarchy;

    public RenameCommand(SelectionService selection, HierarchyViewModel hierarchy)
        : base(selection)
    {
        ArgumentNullException.ThrowIfNull(hierarchy);
        _hierarchy = hierarchy;
    }

    public override bool CanExecute(object? parameter)
    {
        return Selection.Primary is not null;
    }

    protected override void Run()
    {
        _hierarchy.BeginRename(Selection.Primary!.Value);
    }
}

/// <summary>Ctrl+D。選んだものを子孫ごと複製して、写したものを選ぶ。複数を選んでいても 1 回の Undo。</summary>
public sealed class DuplicateCommand : SelectionCommand
{
    private readonly SceneDocument _document;
    private readonly UndoStack _undo;

    public DuplicateCommand(SceneDocument document, SelectionService selection, UndoStack undo)
        : base(selection)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(undo);
        _document = document;
        _undo = undo;
    }

    protected override void Run()
    {
        if (!Selection.Selected.Any(_document.Contains))
        {
            return;
        }
        var command = DuplicateEntitiesCommand.Create(_document, Selection.Selected);
        _undo.Execute(command);
        Selection.Set(command.CopiedRoots, command.CopiedRoots[^1]);
    }
}

/// <summary>Delete。選んだものを子孫ごと消して、選択を空にする。複数を選んでいても 1 回の Undo。</summary>
public sealed class DeleteCommand : SelectionCommand
{
    private readonly SceneDocument _document;
    private readonly UndoStack _undo;

    public DeleteCommand(SceneDocument document, SelectionService selection, UndoStack undo)
        : base(selection)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(undo);
        _document = document;
        _undo = undo;
    }

    protected override void Run()
    {
        if (!Selection.Selected.Any(_document.Contains))
        {
            Selection.Set([], null);
            return;
        }
        _undo.Execute(DeleteEntitiesCommand.Create(_document, Selection.Selected));
        Selection.Set([], null);
    }
}

/// <summary>Hierarchy のコマンドをまとめたもの（<see cref="HierarchyViewModel.Commands"/>）。メニューとショートカットはここから取る。</summary>
public sealed class HierarchyCommands
{
    public HierarchyCommands(SceneDocument document, SelectionService selection, UndoStack undo, HierarchyViewModel hierarchy)
    {
        Rename = new RenameCommand(selection, hierarchy);
        Duplicate = new DuplicateCommand(document, selection, undo);
        Delete = new DeleteCommand(document, selection, undo);
    }

    public RenameCommand Rename { get; }

    public DuplicateCommand Duplicate { get; }

    public DeleteCommand Delete { get; }
}
