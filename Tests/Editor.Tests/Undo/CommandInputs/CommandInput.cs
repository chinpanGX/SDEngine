using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

/// <summary>コマンドのテストの入力に付ける。<paramref name="commandId"/> は、コマンドに付けた <c>[EditorCommand]</c> の ID。</summary>
/// <remarks>コマンドの多くは外から見えない型なので、型ではなく ID で結び付ける。</remarks>
[AttributeUsage(AttributeTargets.Class, Inherited = false)]
internal sealed class CommandInputAttribute(string commandId) : Attribute
{
    public string CommandId { get; } = commandId;
}

/// <summary>コマンド 1 つの、実行→Undo→Redo を確かめるための入力。</summary>
internal interface ICommandInput
{
    /// <summary>毎回、ほかのテストと分けた新しい状態を作る。</summary>
    CommandCase Create();
}

/// <summary>状態の digest と、コマンドを実行して実行したコマンドを返す処理の組。</summary>
/// <param name="owner">テストのあとに片付けるもの（一時フォルダなど）。</param>
internal sealed class CommandCase(Func<ulong> digest, Func<IUndoableCommand> run, IDisposable? owner = null) : IDisposable
{
    public ulong Digest() => digest();

    public IUndoableCommand Run() => run();

    public void Dispose() => owner?.Dispose();

    public static IUndoableCommand Execute(IUndoableCommand command)
    {
        command.Do();
        return command;
    }

    /// <summary>
    /// 履歴に積む操作（ビューモデルの操作など）を実行し、積まれたコマンドを返す。
    /// 中のコマンドの型が外から見えないものでも、実際に積まれたものを確かめられる。
    /// </summary>
    public static IUndoableCommand LastOf(UndoStack undo, Action edit)
    {
        edit();
        var history = undo.Detach();
        undo.Restore(history);
        return history.Undo[^1];
    }
}

/// <summary>片付けの処理を <see cref="IDisposable"/> にする。</summary>
internal sealed class Cleanup(Action action) : IDisposable
{
    public void Dispose() => action();
}
