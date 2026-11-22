using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>Add Component の一覧の 1 項目（FR-INS-04）。追加済みは灰色で選べない（S-03 の「(added)」）。</summary>
public sealed class AddComponentItemViewModel : ObservableObject
{
    private bool _isAdded;

    public AddComponentItemViewModel(string typeName, string category, bool isAdded)
    {
        TypeName = typeName;
        Category = category;
        DisplayName = DisplayNames.Nicify(typeName);
        _isAdded = isAdded;
    }

    /// <summary>表示名（型名を <see cref="DisplayNames.Nicify"/> にしたもの）。</summary>
    public string DisplayName { get; }

    public string TypeName { get; }

    /// <summary>型情報の category（空にはならない。C++ の登録で必須にしている）。</summary>
    public string Category { get; }

    /// <summary>エンティティがすでに持っている。</summary>
    public bool IsAdded
    {
        get => _isAdded;
        internal set
        {
            if (SetProperty(ref _isAdded, value))
            {
                OnPropertyChanged(nameof(IsEnabled));
            }
        }
    }

    public bool IsEnabled => !_isAdded;
}
