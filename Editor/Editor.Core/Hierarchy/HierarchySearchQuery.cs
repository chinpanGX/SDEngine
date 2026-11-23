namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy の検索ボックスの文字（最小の形。D-PH-20）。名前に文字を含むか（大文字と小文字を区別しない）だけを見る。
/// 種類（<c>t:</c>）、空白で区切った語、検索を消したときの展開は、Hierarchy の検索（FR-HIE-06）が足す（D-PH-17）。
/// </summary>
public readonly record struct HierarchySearchQuery(string Text)
{
    /// <summary>文字が空。検索をしていない（ツリーを出す）。</summary>
    public bool IsEmpty => string.IsNullOrEmpty(Text);

    public bool Matches(string name)
    {
        return IsEmpty || name.Contains(Text, StringComparison.OrdinalIgnoreCase);
    }
}