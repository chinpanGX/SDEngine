using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Project;

/// <summary>
/// 型のフィルタの 1 項目。選んでいるかは、Project の検索の文字から計算し、値を持たない
/// （検索欄に手で <c>t:</c> を書いたときも、印が食い違わないようにするため）。
/// </summary>
public sealed class AssetTypeFilterItem(string type, ProjectViewModel project) : ObservableObject
{
    /// <summary>種類の名前。<c>t:</c> の綴りと同じ。</summary>
    public string Type { get; } = type;

    /// <summary>検索の文字に、この種類の語があるか。変えると、検索の文字に語を足すか、語を外す。</summary>
    public bool IsSelected
    {
        get => AssetSearchQuery.Parse(project.SearchText).Types.Contains(Type);
        set
        {
            if (value != IsSelected)
            {
                project.SearchText = AssetSearchQuery.Toggle(project.SearchText, Type);
            }
        }
    }

    /// <summary>検索の文字が変わったことを画面に伝えるだけ。検索の文字は変えない。</summary>
    internal void NotifySelectionChanged() => OnPropertyChanged(nameof(IsSelected));
}
