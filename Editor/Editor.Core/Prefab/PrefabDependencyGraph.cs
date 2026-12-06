using System.Text.RegularExpressions;

namespace SDEngine.Editor.Core.Prefab;

/// <summary>Prefab が中に持つ、ほかの Prefab のインスタンス（入れ子）のつながり。</summary>
public static partial class PrefabDependencyGraph
{
    /// <summary>
    /// <paramref name="container"/> の中に <paramref name="placed"/> のインスタンスを置くと、入れ子が輪になるか。
    /// 置く Prefab が入れ先と同じか、入れ先を中に（何段でも）含むときに真。
    /// </summary>
    /// <param name="container">入れ先の Prefab の GUID（32 桁）。</param>
    /// <param name="placed">置く Prefab の GUID（32 桁）。</param>
    /// <param name="nestedOf">GUID から、その Prefab が中に持つ Prefab の GUID の一覧を引く。引けなければ空（中に何も持たないものとして扱う）。</param>
    public static bool WouldCreateCycle(string container, string placed, Func<string, IReadOnlyList<string>> nestedOf)
    {
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var pending = new Stack<string>([placed]);
        while (pending.TryPop(out var guid))
        {
            if (string.Equals(guid, container, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
            if (seen.Add(guid))
            {
                foreach (var nested in nestedOf(guid))
                {
                    pending.Push(nested);
                }
            }
        }
        return false;
    }

    /// <summary><c>.prefab</c> の文字から、中に置かれた Prefab の GUID を出てくる順に拾う。</summary>
    public static IReadOnlyList<string> SourcePrefabs(string text)
    {
        return SourcePrefab().Matches(text).Select(match => match.Groups[1].Value).ToArray();
    }

    // ファイルを展開せずに、文字から元の Prefab の GUID だけを拾う（すでに輪になったファイルでも、止まらずにたどれる）。
    [GeneratedRegex(@"m_SourcePrefab:\s*\{[^}]*guid:\s*([0-9a-fA-F]{32})")]
    private static partial Regex SourcePrefab();
}
