namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// ドラッグの途中の変更を 1 つにまとめられるコマンド（<see cref="UndoTransaction.Commit"/> が使う）。
/// 続けて実行した同じ対象のコマンドを取り込み、Undo は最初の前の値、Redo は最後の値にする。
/// </summary>
internal interface IMergeableCommand : IUndoableCommand
{
    /// <summary>
    /// <paramref name="next"/> が、このコマンドの <see cref="IUndoableCommand.Do"/> のあとに実行済みの、同じ対象のコマンドなら、
    /// このコマンドに取り込んで真を返す。
    /// </summary>
    bool TryMerge(IUndoableCommand next);
}
