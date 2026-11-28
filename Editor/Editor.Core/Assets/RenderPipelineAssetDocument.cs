using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>アセット参照（Unity の <c>{fileID, guid, type: 2}</c>）。割り当てが無いときは、値ごと null にする。</summary>
public sealed record RenderPipelineAssetReference(long FileId, string Guid);

/// <summary>
/// Render Pipeline Asset の値（S-10。D-ENG-59 (C) の <c>m_</c> の項目）。不変で、編集は <see cref="RenderPipelineAssetDocument"/> が、
/// 値ごと入れ替える（Undo の 1 回が、この値の入れ替え 1 回）。既定は C++ の <c>RenderPipelineAssetDesc</c> と同じ。
/// 列挙は整数（D-ENG-61）で、名前の対応は <see cref="RenderPipelineAssetOptions"/>。
/// </summary>
public sealed record RenderPipelineAssetValues
{
    public int RenderingPath { get; init; }

    public bool DepthPriming { get; init; } = true;

    public bool Hdr { get; init; } = true;

    public int HdrOutput { get; init; }

    public float RenderScale { get; init; } = 1.0f;

    public float ShadowMaxDistance { get; init; } = 150.0f;

    public int ShadowCascadeCount { get; init; } = 4;

    public int ShadowResolution { get; init; } = 2048;

    public int GradingMode { get; init; } = 1;

    public int LutSize { get; init; } = 32;

    public RenderPipelineAssetReference? DefaultVolumeProfile { get; init; }

    public bool ToonReceiveSsao { get; init; }

    public bool ToonReceiveSsr { get; init; }

    public IReadOnlyList<string> RendererFeatures { get; init; } = [];

    public bool SameAs(RenderPipelineAssetValues other)
    {
        return this with { RendererFeatures = [] } == other with { RendererFeatures = [] }
            && RendererFeatures.SequenceEqual(other.RendererFeatures);
    }
}

/// <summary>選択肢の名前と整数の対応（宣言の順に 0 から。D-ENG-61）。</summary>
public static class RenderPipelineAssetOptions
{
    public static readonly IReadOnlyList<string> RenderingPaths = ["Deferred"];

    public static readonly IReadOnlyList<string> GradingModes = ["Low Dynamic Range", "High Dynamic Range"];

    public static readonly IReadOnlyList<string> HdrOutputs = ["Off", "HDR10", "scRGB"];

    public static readonly IReadOnlyList<int> ShadowResolutions = [512, 1024, 2048, 4096];
}

/// <summary>
/// メモリ上の Render Pipeline Asset（S-10、FR-INS-09）。編集はここに入れ、ファイルに書くのは <see cref="Save"/> のとき（未保存の印が付く）。
/// 編集は <see cref="RenderPipelineAssetCommands"/> の Undo のコマンドで行う。知らない項目は <see cref="Extras"/> で保ち、書き戻す。
/// </summary>
public sealed class RenderPipelineAssetDocument : ISavableAsset
{
    private long _revision;
    private long _savedRevision;

    public RenderPipelineAssetDocument(string? path = null, RenderPipelineAssetValues? values = null)
    {
        Path = path;
        Values = values ?? new RenderPipelineAssetValues();
    }

    public string? Path { get; }

    public RenderPipelineAssetValues Values { get; private set; }

    /// <summary>知らない項目（書き戻すために持つ）。</summary>
    internal List<KeyValuePair<string, YamlNode>> Extras { get; } = [];

    /// <summary>読んだファイルの項目の並び（知らない項目も含む）。書き戻すときに、この順で出す。新しく作った文書では空。</summary>
    internal List<string> KeyOrder { get; } = [];

    public string Name => Path is null ? "Untitled" : System.IO.Path.GetFileNameWithoutExtension(Path);

    public string DisplayName => IsDirty ? Name + "*" : Name;

    public bool IsDirty => _revision != _savedRevision;

    public event EventHandler? DirtyChanged;

    public event EventHandler? Saved;

    /// <summary>値が変わったとき（編集、Undo、Redo）。</summary>
    public event EventHandler? Changed;

    /// <summary>値を入れ替える。<paramref name="revisionDelta"/> は、やり直しで +1、元に戻すで -1（元に戻して保存済みと同じになれば、未保存の印が消える）。</summary>
    internal void Apply(RenderPipelineAssetValues values, int revisionDelta)
    {
        var wasDirty = IsDirty;
        Values = values;
        _revision += revisionDelta;
        if (wasDirty != IsDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>外部の変更の取り込みなど、保存済みの内容として値を入れる（未保存の印は付けない）。</summary>
    internal void Load(RenderPipelineAssetValues values)
    {
        Values = values;
        var wasDirty = IsDirty;
        _savedRevision = _revision;
        if (wasDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        Changed?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>まだファイルが無いアセットに、未保存の印を付ける（保存の操作で書かれるように）。</summary>
    internal void MarkUnsaved()
    {
        Apply(Values, 1);
    }

    /// <exception cref="InvalidOperationException">パスが無い。</exception>
    public void Save()
    {
        var path = Path ?? throw new InvalidOperationException("パスの無い Render Pipeline Asset は保存できない");
        var text = RenderPipelineAssetSerializer.Write(this);
        var directory = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(path));
        if (!string.IsNullOrEmpty(directory))
        {
            Directory.CreateDirectory(directory);
        }
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, text, new UTF8Encoding(false));
        File.Move(temporary, path, overwrite: true);
        var wasDirty = IsDirty;
        _savedRevision = _revision;
        if (wasDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        Saved?.Invoke(this, EventArgs.Empty);
    }
}
