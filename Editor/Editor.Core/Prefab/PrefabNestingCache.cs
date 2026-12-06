namespace SDEngine.Editor.Core.Prefab;

/// <summary>
/// Prefab ごとに、中に置かれた Prefab の GUID の一覧を、ファイルの更新時刻とともに覚える（入れ子の循環の検査を速くする）。
/// 更新時刻が変わったファイルだけを読み直す。保存の通知は見ない。UI スレッドだけで使う。
/// </summary>
/// <param name="fullPathOf">GUID から <c>.prefab</c> のフルパスを引く。引けなければ null。</param>
/// <param name="readText">フルパスから文字を読む。読めなければ null（中に何も持たないものとして扱う）。</param>
public sealed class PrefabNestingCache(Func<string, string?> fullPathOf, Func<string, string?> readText)
{
    private readonly Dictionary<string, (DateTime Time, IReadOnlyList<string> Nested)> _entries =
        new(StringComparer.OrdinalIgnoreCase);

    /// <summary>Prefab が中に持つ Prefab の GUID の一覧。引けない、ファイルが無いときは空（覚えていた分も捨てる）。</summary>
    public IReadOnlyList<string> NestedOf(string guid)
    {
        if (fullPathOf(guid) is not { } path || !File.Exists(path))
        {
            _entries.Remove(guid);
            return [];
        }
        var time = File.GetLastWriteTimeUtc(path);
        if (_entries.TryGetValue(guid, out var entry) && entry.Time == time)
        {
            return entry.Nested;
        }
        IReadOnlyList<string> nested = readText(path) is { } text ? PrefabDependencyGraph.SourcePrefabs(text) : [];
        _entries[guid] = (time, nested);
        return nested;
    }
}
