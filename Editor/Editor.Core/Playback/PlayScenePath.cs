namespace SDEngine.Editor.Core.Playback;

/// <summary>再生を始めるときにランタイムへ送る、編集中のシーンのパスを作る。</summary>
public static class PlayScenePath
{
    /// <summary>
    /// プロジェクトの根からの <c>/</c> 区切りのパス。送れるパスが無ければ空。
    /// 保存していないシーン、Prefab を開いているとき、プロジェクトの外のファイルは、空にする。
    /// ランタイムは、プロジェクトの中のシーンしか読み直せないため。
    /// </summary>
    public static string Resolve(string projectRoot, string? sceneFilePath, bool isPrefabOpen)
    {
        if (string.IsNullOrEmpty(sceneFilePath) || isPrefabOpen)
        {
            return string.Empty;
        }
        // 先頭の文字を比べると、名前の始まりが同じ隣のフォルダを中と間違える。相対パスにして調べる。
        var relative = Path.GetRelativePath(projectRoot, Path.GetFullPath(sceneFilePath, projectRoot));
        var isOutside = relative == "." || relative == ".."
            || relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal)
            || Path.IsPathRooted(relative);
        return isOutside ? string.Empty : relative.Replace(Path.DirectorySeparatorChar, '/');
    }
}
