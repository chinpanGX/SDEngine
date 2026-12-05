using System.Windows.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// 今の選択（<see cref="SelectionService"/>）に対して動く、Hierarchy の <see cref="ICommand"/> の土台。
/// 選択が変わったら <see cref="CanExecuteChanged"/> を出す。Edit メニュー、右クリックのメニュー、ショートカットが同じものを呼ぶ。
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

    /// <summary>選択のほかの理由で、実行できるかが変わったときに呼ぶ。</summary>
    protected void RaiseCanExecuteChanged()
    {
        CanExecuteChanged?.Invoke(this, EventArgs.Empty);
    }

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

/// <summary>
/// 右クリックの Prefab の Unpack と Unpack Completely。選んだものが属するインスタンスを、普通のエンティティに戻す。
/// 複数を選んでいても 1 回の Undo。選んだものにインスタンスが無ければ押せない。
/// </summary>
public sealed class UnpackPrefabCommand : SelectionCommand
{
    private readonly SceneDocument _document;
    private readonly PrefabUnpacker _unpacker;
    private readonly bool _completely;

    public UnpackPrefabCommand(SceneDocument document, SelectionService selection, UndoStack undo, bool completely)
        : base(selection)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(undo);
        _document = document;
        _unpacker = new PrefabUnpacker(document, undo);
        _completely = completely;
        // つながりは、選択が同じままでも変わる（Unpack とその Undo、Prefab の作成、シーンの入れ替え）。
        document.Changed += (_, e) =>
        {
            if (e.Changes.Any(change => change is PrefabLinkChanged or EntityCreated or DocumentReplaced))
            {
                RaiseCanExecuteChanged();
            }
        };
    }

    public override bool CanExecute(object? parameter)
    {
        return Selection.Selected.Any(id => _document.Find(id)?.PrefabLink is not null);
    }

    protected override void Run()
    {
        _ = _completely ? _unpacker.UnpackCompletely(Selection.Selected) : _unpacker.Unpack(Selection.Selected);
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
        Unpack = new UnpackPrefabCommand(document, selection, undo, completely: false);
        UnpackCompletely = new UnpackPrefabCommand(document, selection, undo, completely: true);
    }

    public RenameCommand Rename { get; }

    public DuplicateCommand Duplicate { get; }

    public DeleteCommand Delete { get; }

    public UnpackPrefabCommand Unpack { get; }

    public UnpackPrefabCommand UnpackCompletely { get; }
}
