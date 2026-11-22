namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// <see cref="UndoStack.BeginTransaction"/> が返す、ドラッグ 1 回分のまとまり。
/// 途中の変更（<see cref="Apply"/>）はデータに反映するが Undo には積まず、<see cref="Commit"/> で「開始の値 → 最後の値」の 1 項目を積む。
/// <see cref="Cancel"/> は開始の値に戻し、何も積まない。Commit も Cancel もしないで Dispose したときは Cancel と同じ。
/// </summary>
public sealed class UndoTransaction : IDisposable
{
    private readonly UndoStack _stack;
    private readonly List<IUndoableCommand> _applied = [];
    private bool _closed;

    internal UndoTransaction(UndoStack stack, string name)
    {
        _stack = stack;
        Name = name;
    }

    public string Name { get; }

    /// <summary>コマンドを実行して、取り消せるように覚える。</summary>
    /// <exception cref="InvalidOperationException">すでに Commit か Cancel をした。</exception>
    public void Apply(IUndoableCommand command)
    {
        ThrowIfClosed();
        command.Do();
        _applied.Add(command);
    }

    /// <summary>
    /// 変更を 1 項目として積む。同じ対象で連続する <see cref="SetFieldsCommand"/> など（<see cref="IMergeableCommand"/>）は 1 つにまとめる
    /// （Undo は最初の前の値、Redo は最後の値）ので、履歴は長さによらず小さい。変更が無ければ何も積まない。
    /// </summary>
    public void Commit()
    {
        ThrowIfClosed();
        _closed = true;
        try
        {
            var merged = new List<IUndoableCommand>();
            foreach (var command in _applied)
            {
                if (merged.Count > 0 && merged[^1] is IMergeableCommand last && last.TryMerge(command))
                {
                    continue;
                }
                merged.Add(command);
            }

            if (merged.Count == 1)
            {
                _stack.Push(merged[0]);
            }
            else if (merged.Count > 1)
            {
                _stack.Push(new CompositeCommand(Name, merged));
            }
        }
        finally
        {
            _stack.CloseTransaction(this);
        }
    }

    /// <summary>開始の値に戻し、何も積まない（ギズモの取りやめ）。</summary>
    public void Cancel()
    {
        ThrowIfClosed();
        Rollback();
    }

    public void Dispose()
    {
        if (!_closed)
        {
            Rollback();
        }
    }

    private void Rollback()
    {
        _closed = true;
        try
        {
            for (var index = _applied.Count - 1; index >= 0; --index)
            {
                _applied[index].Undo();
            }
        }
        finally
        {
            _stack.CloseTransaction(this);
        }
    }

    private void ThrowIfClosed()
    {
        if (_closed)
        {
            throw new InvalidOperationException("トランザクションはすでに閉じている");
        }
    }
}
