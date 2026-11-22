using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy の 1 行（FR-HIE-01）。エンティティ 1 つにつき 1 つで、ツリーが変わっても同じ行のオブジェクトを使い続ける
/// （画面の行の入れ物の使い回しと、選択の見た目を保つため）。先頭の「シーンの行」だけは <see cref="IsSceneRow"/> が真。
/// <see cref="IsExpanded"/> 以外は <see cref="HierarchyViewModel"/> が決める（画面からは書かない）。
/// </summary>
public sealed partial class HierarchyRowViewModel : ObservableObject
{
    [ObservableProperty]
    private string _name;

    [ObservableProperty]
    private int _depth;

    [ObservableProperty]
    private bool _hasChildren;

    [ObservableProperty]
    private bool _showExpander;

    [ObservableProperty]
    private bool _isExpanded;

    [ObservableProperty]
    private bool _isSelected;

    internal HierarchyRowViewModel(EntityId id, string name, bool isSceneRow = false)
    {
        Id = id;
        IsSceneRow = isSceneRow;
        _name = name;
    }

    /// <summary>エンティティの ID。シーンの行は default。</summary>
    public EntityId Id { get; }

    public bool IsSceneRow { get; }

    /// <summary>開閉が変わった。画面の開閉ボタンと <see cref="HierarchyViewModel"/> の両方から変わる。</summary>
    internal event Action<HierarchyRowViewModel>? ExpandedChanged;

    partial void OnIsExpandedChanged(bool value)
    {
        ExpandedChanged?.Invoke(this);
    }
}