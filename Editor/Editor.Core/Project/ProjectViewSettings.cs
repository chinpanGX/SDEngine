using System.Text.Json;

namespace SDEngine.Editor.Core.Project;

/// <summary>
/// Project パネルの表示の設定（アイコンの大きさ）を、設定のフォルダの <c>Project.json</c> に読み書きする。
/// 読めないときは既定の大きさで始め、書けないときは表示を続ける（次の起動で既定に戻るだけ）。
/// </summary>
public static class ProjectViewSettings
{
    /// <summary>設定のファイルが無いときと壊れているときの、アイコンの大きさ（px）。</summary>
    public const double DefaultIconSize = 64;

    /// <summary>アイコンの大きさを読む。値は範囲に寄せない（寄せるのは <see cref="ProjectViewModel.IconSize"/>）。</summary>
    /// <param name="path">設定のファイル。null なら読まない。</param>
    public static double Load(string? path)
    {
        if (path is null || !File.Exists(path))
        {
            return DefaultIconSize;
        }
        try
        {
            return JsonSerializer.Deserialize<Saved>(File.ReadAllText(path))?.IconSize ?? DefaultIconSize;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException)
        {
            // 読めない設定は捨てて、既定で始める。
            return DefaultIconSize;
        }
    }

    /// <summary>アイコンの大きさを書く。フォルダが無ければ作る。</summary>
    /// <param name="path">設定のファイル。null なら書かない。</param>
    public static void Save(string? path, double iconSize)
    {
        if (path is null)
        {
            return;
        }
        try
        {
            if (Path.GetDirectoryName(path) is { Length: > 0 } directory)
            {
                Directory.CreateDirectory(directory);
            }
            File.WriteAllText(path, JsonSerializer.Serialize(new Saved(iconSize)));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // 残せなくても、表示は続ける（次の起動で既定に戻るだけ）。
        }
    }

    private sealed record Saved(double IconSize);
}
