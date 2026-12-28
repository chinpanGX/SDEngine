namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 書き出すシーンの一覧のファイルの <c>path</c> を、GUID の表の今のパスに合わせる。
/// Runtime は <c>path</c> でシーンを開くので、シーンを動かしたら直す。
/// </summary>
public static class EditorBuildSettingsPaths
{
    /// <summary>
    /// ファイルの <c>path</c> を書き直したら真。ファイルが無い、変わる <c>path</c> が無いなら偽。
    /// 読めない、書けないときは、例外を投げずに <paramref name="failed"/> に文を渡し、偽を返す（シーンの移動は済んでいるため）。
    /// </summary>
    /// <remarks>開いている文書は使わない。使うと、保存していない編集まで書いてしまう。</remarks>
    public static bool Update(AssetDatabase database, Action<string> failed)
    {
        var file = database.FullPath(EditorBuildSettingsSerializer.AssetPath);
        if (!File.Exists(file))
        {
            return false;
        }
        try
        {
            var current = EditorBuildSettingsSerializer.ReadFile(file, database);
            if (EditorBuildSettingsSerializer.ReadFile(file).Scenes.SequenceEqual(current.Scenes))
            {
                return false;
            }
            current.Save();
            return true;
        }
        catch (Exception exception) when (exception is EditorBuildSettingsException or IOException or UnauthorizedAccessException)
        {
            failed($"書き出すシーンの一覧の path を直せない: {EditorBuildSettingsSerializer.AssetPath}: {exception.Message}");
            return false;
        }
    }

    /// <summary>
    /// 今 1 回と、GUID の表を作り直すたびに <see cref="Update"/> を呼ぶ。書き直したら <paramref name="ledger"/> に控える
    /// （控えないと、ファイル監視が Project の一覧を読み直し、名前の編集が消える）。
    /// </summary>
    public static void Attach(AssetDatabase database, OwnWriteLedger ledger, Action<string> failed)
    {
        database.Refreshed += UpdateAndRecord;
        UpdateAndRecord();

        void UpdateAndRecord()
        {
            if (Update(database, failed))
            {
                ledger.Record(database.FullPath(EditorBuildSettingsSerializer.AssetPath));
            }
        }
    }
}
