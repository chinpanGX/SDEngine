namespace SDEngine.Editor.Core.Undo;

/// <summary>
/// Undo に積む 1 つの操作。エディタのデータ（<c>SceneDocument</c>）だけを変える。
/// ランタイムへの送信は、データの変更の通知から FR-EDT-03 の仕組みが行うので、コマンドは通信を知らない。
/// </summary>
public interface IUndoableCommand
{
    /// <summary>画面に出す名前（Edit メニューなど）。</summary>
    string Name { get; }

    void Do();

    void Undo();
}
