namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// スクリプトのビルドを始める時を決める。エディタにフォーカスが戻ったとき、変更の記録があれば 1 回だけビルドする。
/// 起動時は、DLL が無いか、どれかのスクリプトより古ければビルドする。
/// </summary>
/// <param name="recorder">スクリプトの変更の記録。</param>
/// <param name="projectDir">プロジェクトのフォルダ（<c>Assets/</c> と <c>Library/</c> を持つ）。</param>
/// <param name="build">ビルドの本体。テストでは差し替える。</param>
public sealed class ScriptBuildCoordinator(ScriptChangeRecorder recorder, string projectDir, Func<string, ScriptBuildResult> build)
{
    /// <summary>直近のビルドの結果。まだビルドしていなければ null。</summary>
    public ScriptBuildResult? LastResult { get; private set; }

    /// <summary>直近のビルドが失敗したか。まだビルドしていなければ false。</summary>
    public bool HasBuildFailed => LastResult is { Succeeded: false };

    /// <summary>ビルドが終わったとき。</summary>
    public event Action<ScriptBuildResult>? BuildCompleted;

    /// <summary>エディタにフォーカスが戻ったときに呼ぶ。ビルドしたら true。</summary>
    public bool OnActivated()
    {
        if (!recorder.HasChanges)
        {
            return false;
        }
        Build();
        return true;
    }

    /// <summary>起動時に呼ぶ。DLL が無いか古いときだけビルドする。ビルドしたら true。</summary>
    public bool BuildOnStartup()
    {
        try
        {
            if (!IsOutputStale(projectDir))
            {
                return false;
            }
        }
        catch (Exception ex) when (IsFileOrProcessFailure(ex))
        {
            // 古いかどうかを調べられないときも、起動は続ける。ビルドはしていないので false を返す。
            Complete(Failure(ex));
            return false;
        }
        Build();
        return true;
    }

    /// <summary>スクリプトがあり、DLL が無いか、いちばん古い DLL よりも新しいスクリプトがあるか。</summary>
    public static bool IsOutputStale(string projectDir)
    {
        var assetsDir = Path.Combine(projectDir, "Assets");
        if (!Directory.Exists(assetsDir))
        {
            return false;
        }
        var scripts = Directory.EnumerateFiles(assetsDir, "*", SearchOption.AllDirectories)
            .Where(ScriptChangeRecorder.IsScriptFile)
            .ToList();
        if (scripts.Count == 0)
        {
            return false;
        }
        // テスト用の DLL も、スクリプトからビルドする出力なので、同じに見る。
        var dlls = new[] { ScriptBuilder.OutputDirectory(projectDir), ScriptBuilder.TestOutputDirectory(projectDir) }
            .Where(Directory.Exists)
            .SelectMany(dir => Directory.GetFiles(dir, "*.dll"))
            .ToArray();
        if (dlls.Length == 0)
        {
            return true;
        }
        var oldestDll = dlls.Min(File.GetLastWriteTimeUtc);
        return scripts.Any(script => File.GetLastWriteTimeUtc(script) > oldestDll);
    }

    private void Build()
    {
        // ビルドの途中の保存も次のビルドに入るよう、始める前に消す。
        recorder.Clear();
        ScriptBuildResult result;
        try
        {
            result = build(projectDir);
        }
        catch (Exception ex) when (IsFileOrProcessFailure(ex))
        {
            result = Failure(ex);
        }
        Complete(result);
    }

    private void Complete(ScriptBuildResult result)
    {
        LastResult = result;
        BuildCompleted?.Invoke(result);
    }

    // ファイルの書き込み、フォルダの列挙、コンパイラの起動の失敗は、ウィンドウの処理まで抜けるとエディタが異常終了する。
    // そのため、ビルドの失敗として Console に出す。それ以外の例外は、バグなので握りつぶさない。
    private static bool IsFileOrProcessFailure(Exception ex) =>
        ex is IOException or UnauthorizedAccessException or InvalidOperationException;

    private static ScriptBuildResult Failure(Exception ex) =>
        new([new ScriptBuildError("", 0, $"スクリプトのビルドを実行できませんでした: {ex.Message}")], []);
}
