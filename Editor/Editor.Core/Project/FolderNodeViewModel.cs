using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Project;

/// <summary>フォルダツリーの 1 つのフォルダ（FR-PRJ-01）。</summary>
public sealed partial class FolderNodeViewModel : ObservableObject
{
    public FolderNodeViewModel(string name, string relativePath)
    {
        Name = name;
        RelativePath = relativePath;
    }

    public string Name { get; }

    /// <summary>リポジトリの直下からの「/」区切りの相対パス。</summary>
    public string RelativePath { get; }

    public ObservableCollection<FolderNodeViewModel> Children { get; } = [];

    /// <summary>ツリーの根か（パンくずの先頭の区切りを隠すのに使う）。</summary>
    public bool IsRoot { get; init; }

    [ObservableProperty]
    private bool _isExpanded;

    /// <summary>ツリーでの選択。<see cref="ProjectViewModel"/> が選んだフォルダに合わせ、TreeViewItem に結び付ける。</summary>
    [ObservableProperty]
    private bool _isSelected;
}
