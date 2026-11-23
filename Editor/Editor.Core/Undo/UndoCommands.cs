using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Undo;

/// <summary>入力中の文字を確定する（フォーカスのある入力欄の値を、データに反映する）。</summary>
public interface IPendingInputCommitter
{
    void Commit();
}

/// <summary>
/// Undo と Redo の <see cref="ICommand"/>。実行の最初に入力中の文字を確定し（確定が 1 つのコマンドとして積まれる）、
/// そのあとで <see cref="UndoStack.Undo"/> / <see cref="UndoStack.Redo"/> を呼ぶ（FR-SV-01 の「確定してから Undo」と同じ順）。
/// Edit メニューと、FR-EDT-07 の Ctrl+Z / Ctrl+Y が同じものを使う。
/// </summary>
public sealed class UndoCommands
{
    private readonly UndoStack _stack;
    private readonly IPendingInputCommitter _committer;
    private readonly RelayCommand _undoCommand;
    private readonly RelayCommand _redoCommand;

    public UndoCommands(UndoStack stack, IPendingInputCommitter committer)
    {
        _stack = stack;
        _committer = committer;
        _undoCommand = new RelayCommand(RunUndo, () => _stack.CanUndo);
        _redoCommand = new RelayCommand(RunRedo, () => _stack.CanRedo);
        _stack.Changed += (_, _) =>
        {
            _undoCommand.NotifyCanExecuteChanged();
            _redoCommand.NotifyCanExecuteChanged();
        };
    }

    public ICommand UndoCommand => _undoCommand;

    public ICommand RedoCommand => _redoCommand;

    private void RunUndo()
    {
        _committer.Commit();
        _stack.Undo();
    }

    private void RunRedo()
    {
        _committer.Commit();
        _stack.Redo();
    }
}
