namespace SDEngine.Editor.Core.Inspector;

/// <summary>Add Component の 1 つのカテゴリ。<see cref="Items"/> は表示名の順。</summary>
public sealed record AddComponentCategoryViewModel(string Name, IReadOnlyList<AddComponentItemViewModel> Items);
