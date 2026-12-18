using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// スクリプト（<c>.cpp</c>、<c>.h</c>、<c>.asmdef</c>）の変更があったことを覚えておく。
/// 書いている途中の保存のたびにビルドしないよう、ここでは記録だけをして、ビルドは呼ぶ側が決めた時に始める。
/// </summary>
public sealed class ScriptChangeRecorder : IDisposable
{
    private static readonly string[] s_scriptExtensions = [".cpp", ".h", ".asmdef"];
    private readonly IFileChangeSource _source;

    public ScriptChangeRecorder(IFileChangeSource source)
    {
        _source = source;
        _source.Changed += OnChanged;
    }

    /// <summary>前に <see cref="Clear"/> してから、スクリプトの変更があったか。</summary>
    public bool HasChanges { get; private set; }

    public void Clear() => HasChanges = false;

    public static bool IsScriptFile(string path) =>
        s_scriptExtensions.Contains(Path.GetExtension(path), StringComparer.OrdinalIgnoreCase);

    // 名前の変更は、監視が削除と作成の 2 件に分けて届けるので、種類を問わずパスだけを見る。
    private void OnChanged(IReadOnlyList<FileChange> changes)
    {
        if (changes.Any(change => IsScriptFile(change.FullPath)))
        {
            HasChanges = true;
        }
    }

    public void Dispose() => _source.Changed -= OnChanged;
}
