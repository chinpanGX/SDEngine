namespace SDEngine.Editor.Registration;

/// <summary>
/// パネルの画面（<c>UserControl</c>）に付け、どの ViewModel の画面かを示す（FR-EDT-11）。
/// 画面と ViewModel の対応にも、一覧のファイルは持たない。
/// 画面は public で、引数の無いコンストラクタを持つこと。ViewModel は <c>DataContext</c> に入る。
/// </summary>
[AttributeUsage(AttributeTargets.Class, AllowMultiple = false, Inherited = false)]
public sealed class EditorPanelViewAttribute : Attribute
{
    public EditorPanelViewAttribute(Type viewModelType)
    {
        ViewModelType = viewModelType;
    }

    public Type ViewModelType { get; }
}
