using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// プロジェクトの設定のアセット（<c>Assets/Settings/*.asset</c>）の、メモリ上の文書の共通の部分。
/// 編集はここに入れ、ファイルに書くのは <see cref="Save"/> のとき。知らない最上位の項目は <see cref="Extras"/> で保ち、書き戻す。
/// Runtime はファイルの変更を監視して読み直すので、保存すれば再生中にも効く。
/// </summary>
/// <typeparam name="T">設定の値。不変で、編集は値ごと入れ替える。</typeparam>
public abstract class SettingsAssetDocument<T> : ISavableAsset
{
    private long _revision;
    private long _savedRevision;

    private protected SettingsAssetDocument(string? path, T value)
    {
        Path = path;
        Value = value;
    }

    public string? Path { get; private set; }

    private protected T Value { get; private set; }

    /// <summary>保存できないときの文に入れる、設定の名前。</summary>
    private protected abstract string Label { get; }

    /// <summary>知らない最上位の項目（書き戻すために持つ）。</summary>
    internal List<KeyValuePair<string, YamlNode>> Extras { get; } = [];

    /// <summary>読んだファイルの最上位の項目の並び。新しく作った文書では空。</summary>
    internal List<string> KeyOrder { get; } = [];

    public string Name => Path is null ? "Untitled" : System.IO.Path.GetFileNameWithoutExtension(Path);

    public string DisplayName => IsDirty ? Name + "*" : Name;

    public bool IsDirty => _revision != _savedRevision;

    public event EventHandler? DirtyChanged;

    public event EventHandler? Saved;

    /// <summary>値が変わったとき（編集、Undo、Redo）。</summary>
    public event EventHandler? Changed;

    /// <summary>ファイルに書く文字列。</summary>
    private protected abstract string Write();

    /// <summary>値を入れ替える。<paramref name="revisionDelta"/> は、やり直しで +1、元に戻すで -1。</summary>
    internal void Apply(T value, int revisionDelta)
    {
        var wasDirty = IsDirty;
        Value = value;
        _revision += revisionDelta;
        if (wasDirty != IsDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>
    /// ファイルを動かしたあとに、文書のパスだけを替える。未保存の印は変えない。
    /// 名前を出している画面が読み直せるように、<see cref="Changed"/> を出す。
    /// </summary>
    internal void MoveTo(string path)
    {
        Path = path;
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <exception cref="InvalidOperationException">パスが無い。</exception>
    public void Save()
    {
        var path = Path ?? throw new InvalidOperationException($"パスの無い{Label}は保存できない");
        var text = Write();
        var directory = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(path));
        if (!string.IsNullOrEmpty(directory))
        {
            Directory.CreateDirectory(directory);
        }
        // Runtime が監視して読むので、書きかけのファイルを読ませないよう、一時ファイルから置き換える。
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, text, new UTF8Encoding(false));
        File.Move(temporary, path, overwrite: true);
        MarkSaved();
        Saved?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>今の値を、ファイルと同じ（未保存でない）とみなす。</summary>
    internal void MarkSaved()
    {
        var wasDirty = IsDirty;
        _savedRevision = _revision;
        if (wasDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
    }
}
