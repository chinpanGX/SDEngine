namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// Undo / Redo の履歴。履歴の上限は置かない（メモリが問題になったら測って決める）。
/// 新しいコマンドを積んだら、Redo の並びは捨てる。
/// トランザクション（ドラッグなど）が開いている間の <see cref="Undo"/> と <see cref="Redo"/> は何もしない。
/// </summary>
public sealed class UndoStack
{
    private readonly List<IUndoableCommand> _undo = [];
    private readonly List<IUndoableCommand> _redo = [];
    private UndoTransaction? _transaction;

    /// <summary>履歴（<see cref="CanUndo"/>、<see cref="CanRedo"/>、件数）が変わったとき、またはトランザクションの開始と終了のとき。</summary>
    public event EventHandler? Changed;

    public bool CanUndo => _transaction is null && _undo.Count > 0;

    public bool CanRedo => _transaction is null && _redo.Count > 0;

    public int UndoCount => _undo.Count;

    public int RedoCount => _redo.Count;

    public bool IsTransactionOpen => _transaction is not null;

    /// <summary>次の Undo で戻るコマンドの名前。無ければ null。</summary>
    public string? NextUndoName => _undo.Count > 0 ? _undo[^1].Name : null;

    /// <summary>次の Redo でやり直すコマンドの名前。無ければ null。</summary>
    public string? NextRedoName => _redo.Count > 0 ? _redo[^1].Name : null;

    /// <summary>コマンドを実行して積む。<c>Do()</c> が例外を出したときは、積まない。</summary>
    /// <exception cref="InvalidOperationException">トランザクションが開いている（<see cref="UndoTransaction.Apply"/> を使う）。</exception>
    public void Execute(IUndoableCommand command)
    {
        if (_transaction is not null)
        {
            throw new InvalidOperationException("トランザクションが開いている間は Execute できない（UndoTransaction.Apply を使う）");
        }
        command.Do();
        Push(command);
    }

    public void Undo()
    {
        if (!CanUndo)
        {
            return;
        }
        var command = _undo[^1];
        command.Undo();
        _undo.RemoveAt(_undo.Count - 1);
        _redo.Add(command);
        RaiseChanged();
    }

    public void Redo()
    {
        if (!CanRedo)
        {
            return;
        }
        var command = _redo[^1];
        command.Do();
        _redo.RemoveAt(_redo.Count - 1);
        _undo.Add(command);
        RaiseChanged();
    }

    /// <summary>
    /// ドラッグのような、途中の変更をまとめて 1 回の Undo にする操作を始める。
    /// 閉じる（<see cref="UndoTransaction.Commit"/>、<see cref="UndoTransaction.Cancel"/>、Dispose）まで、次のトランザクションは始められない。
    /// </summary>
    /// <exception cref="InvalidOperationException">すでにトランザクションが開いている。</exception>
    public UndoTransaction BeginTransaction(string name)
    {
        if (_transaction is not null)
        {
            throw new InvalidOperationException("トランザクションがすでに開いている");
        }
        _transaction = new UndoTransaction(this, name);
        RaiseChanged();
        return _transaction;
    }

    /// <summary>
    /// 履歴をすべて捨てる（シーンを開く、New Scene。別のシーンの編集は戻せないため）。トランザクションが開いている間は何もしない。
    /// </summary>
    public void Clear()
    {
        if (_transaction is not null || (_undo.Count == 0 && _redo.Count == 0))
        {
            return;
        }
        _undo.Clear();
        _redo.Clear();
        RaiseChanged();
    }

    /// <summary>履歴を取り外して返し、空にする（Prefab Mode に入るとき。<see cref="Restore"/> で戻す）。</summary>
    public UndoHistory Detach()
    {
        var history = new UndoHistory([.. _undo], [.. _redo]);
        _undo.Clear();
        _redo.Clear();
        RaiseChanged();
        return history;
    }

    /// <summary>今の履歴を捨てて、取り外した履歴に戻す。</summary>
    public void Restore(UndoHistory history)
    {
        _undo.Clear();
        _redo.Clear();
        _undo.AddRange(history.Undo);
        _redo.AddRange(history.Redo);
        RaiseChanged();
    }

    /// <summary>すでに実行したコマンドを積む（トランザクションの Commit が使う）。</summary>
    internal void Push(IUndoableCommand command)
    {
        _undo.Add(command);
        _redo.Clear();
        RaiseChanged();
    }

    internal void CloseTransaction(UndoTransaction transaction)
    {
        if (ReferenceEquals(_transaction, transaction))
        {
            _transaction = null;
            RaiseChanged();
        }
    }

    private void RaiseChanged()
    {
        Changed?.Invoke(this, EventArgs.Empty);
    }
}

/// <summary>取り外した Undo の履歴（<see cref="UndoStack.Detach"/>）。</summary>
public sealed record UndoHistory(IReadOnlyList<IUndoableCommand> Undo, IReadOnlyList<IUndoableCommand> Redo);
