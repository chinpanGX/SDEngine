namespace SDEngine.Editor.Core.Registration;

/// <summary>
/// 編集のコマンド（<see cref="Undo.IUndoableCommand"/> を実装する型）に付ける。<see cref="EditorRegistry"/> が拾うので、
/// コマンドを足すのに一覧や switch の変更は要らない。登録された型を列挙して、すべてのコマンドを同じ手順で確かめられる。
/// </summary>
[AttributeUsage(AttributeTargets.Class, AllowMultiple = false, Inherited = false)]
public sealed class EditorCommandAttribute : Attribute
{
    /// <param name="id">コマンドの ID。登録の一覧で重なってはいけない。</param>
    public EditorCommandAttribute(string id)
    {
        Id = id;
    }

    public string Id { get; }
}
