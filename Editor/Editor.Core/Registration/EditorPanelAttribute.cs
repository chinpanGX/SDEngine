namespace SDEngine.Editor.Core.Registration;

/// <summary>
/// パネルの ViewModel に付ける。起動時に <see cref="EditorRegistry"/> が拾うので、パネルを足すのに一覧や switch の変更は要らない（D-EDT-09）。
/// 既定の置き場は持たない。既定レイアウトに無いパネルは、Window メニューから開いたときにフロートで出る。
/// 対象は public で、引数の無いコンストラクタを持つクラス。
/// </summary>
[AttributeUsage(AttributeTargets.Class, AllowMultiple = false, Inherited = false)]
public sealed class EditorPanelAttribute : Attribute
{
    /// <param name="id">パネルの ID（AvalonDock の ContentId）。</param>
    /// <param name="title">タブと Window メニューに出す名前。</param>
    public EditorPanelAttribute(string id, string title)
    {
        Id = id;
        Title = title;
    }

    public string Id { get; }

    public string Title { get; }
}
