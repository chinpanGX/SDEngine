using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Material の色（<c>m_Colors</c> の <c>{r, g, b, a}</c>）。</summary>
public readonly record struct MaterialColor(float R, float G, float B, float A);

/// <summary>Material のテクスチャの参照（<c>m_TexEnvs</c> の <c>m_Texture</c>）。<see cref="Guid"/> が null のときは割り当て無し。</summary>
public readonly record struct MaterialTexture(string? Guid, long FileId)
{
    public static MaterialTexture None => new(null, 0);

    public bool IsNone => Guid is null;
}

/// <summary>.mat を読めない、書けない。</summary>
public sealed class MaterialException(string message, Exception? inner = null) : Exception(message, inner);

/// <summary>
/// メモリ上の Material。.mat の本文（<c>Material:</c> の下の辞書）を木のまま持ち、
/// URP の Lit のプロパティ（<c>m_SavedProperties</c> の <c>m_TexEnvs</c>、<c>m_Floats</c>、<c>m_Colors</c>）を名前で読み書きする。
/// 知らないプロパティと、知らない項目（<c>m_ShaderKeywords</c> など）は、木にそのまま残るので、書き戻される。
/// 編集で未保存マーク（<see cref="DisplayName"/> の *）が付き、<see cref="DirtyAssetTracker"/> に載せると保存の操作で書かれる。
/// 編集の Undo は <c>SetMaterialPropertyCommand</c> が、<see cref="Snapshot"/> と <see cref="Restore"/> で行う。
/// </summary>
public sealed class MaterialDocument : ISavableAsset
{
    /// <summary>Unity の Material のクラス ID。</summary>
    public const int ClassId = 21;

    /// <summary>メインオブジェクトの fileID（<c>.meta</c> の <c>mainObjectFileID</c>）。</summary>
    public const long MainFileId = 2100000;

    private YamlNode _body;
    private long _revision;
    private long _savedRevision;
    // 保存した（または読んだ）ときの内容。Undo などで保存した内容へ戻ったとき、未保存の印を消すために比べる。
    private string? _savedText;
    // 0 より大きい間は、項目を書いても Changed を出さない（途中の形を外へ見せないため）。
    private int _batch;

    internal MaterialDocument(YamlNode body, string? path, long fileId = MainFileId)
    {
        _body = body;
        Path = path;
        FileId = fileId;
        _savedText = MaterialSerializer.Write(this);
    }

    /// <summary>ファイルのパス。まだ無いときは null。</summary>
    public string? Path { get; }

    /// <summary>横の <c>.meta</c> の GUID（32 桁の 16 進）。<c>.meta</c> が無い、または読めないときは null（ランタイムへ送れない）。</summary>
    public string? Guid { get; internal set; }

    public long FileId { get; }

    public string Name =>
        _body.GetText("m_Name") is { Length: > 0 } name ? name : Path is null ? "Untitled" : System.IO.Path.GetFileNameWithoutExtension(Path);

    /// <summary>未保存のとき、名前のあとに * を付けた名前。</summary>
    public string DisplayName => IsDirty ? Name + "*" : Name;

    public bool IsDirty => _revision != _savedRevision;

    public event EventHandler? DirtyChanged;

    /// <summary>ファイルに書いたあと（ファイル監視が、自分の書き込みを無視するために使う）。</summary>
    public event EventHandler? Saved;

    /// <summary>内容が変わったとき（編集、Undo、Redo）。</summary>
    public event EventHandler? Changed;

    internal YamlNode Body => _body;

    /// <summary>URP の Lit の Material を、既定の値で作る。</summary>
    public static MaterialDocument CreateLit(string name, string? path = null)
    {
        var body = YamlNode.Map(false);
        body.Entries.Add(new("serializedVersion", YamlNode.Scalar("8")));
        body.Entries.Add(new("m_ObjectHideFlags", YamlNode.Scalar("0")));
        body.Entries.Add(new("m_Name", YamlNode.Scalar(name)));
        body.Entries.Add(new("m_Shader", ShaderNode(BuiltinAssets.Guid, BuiltinAssets.LitShader.FileId, 0)));
        body.Entries.Add(new("m_ShaderKeywords", YamlNode.Scalar(string.Empty)));
        var saved = YamlNode.Map(false);
        saved.Entries.Add(new("serializedVersion", YamlNode.Scalar("3")));
        saved.Entries.Add(new("m_TexEnvs", YamlNode.Seq(false)));
        saved.Entries.Add(new("m_Floats", YamlNode.Seq(false)));
        saved.Entries.Add(new("m_Colors", YamlNode.Seq(false)));
        body.Entries.Add(new("m_SavedProperties", saved));
        var document = new MaterialDocument(body, path);
        foreach (var texture in LitMaterialProperties.TextureNames)
        {
            document.SetTexture(texture, MaterialTexture.None);
        }
        foreach (var (key, value) in LitMaterialProperties.FloatDefaults)
        {
            document.SetFloat(key, value);
        }
        foreach (var (key, value) in LitMaterialProperties.ColorDefaults)
        {
            document.SetColor(key, value);
        }
        document._savedRevision = document._revision;
        document._savedText = MaterialSerializer.Write(document);
        return document;
    }

    /// <summary>粒用の光を受けない材質（Particles/Unlit）を、既定の値で作る。</summary>
    public static MaterialDocument CreateParticlesUnlit(string name, string? path = null)
    {
        return CreateParticles(name, path, ParticlesUnlitProperties.Change);
    }

    /// <summary>粒用の光を受ける材質（Particles/Lit）を、既定の値で作る。</summary>
    public static MaterialDocument CreateParticlesLit(string name, string? path = null)
    {
        return CreateParticles(name, path, ParticlesLitProperties.Change);
    }

    private static MaterialDocument CreateParticles(string name, string? path, ShaderChange shader)
    {
        var body = YamlNode.Map(false);
        body.Entries.Add(new("serializedVersion", YamlNode.Scalar("8")));
        body.Entries.Add(new("m_ObjectHideFlags", YamlNode.Scalar("0")));
        body.Entries.Add(new("m_Name", YamlNode.Scalar(name)));
        body.Entries.Add(new("m_ShaderKeywords", YamlNode.Scalar(string.Empty)));
        var saved = YamlNode.Map(false);
        saved.Entries.Add(new("serializedVersion", YamlNode.Scalar("3")));
        saved.Entries.Add(new("m_TexEnvs", YamlNode.Seq(false)));
        saved.Entries.Add(new("m_Floats", YamlNode.Seq(false)));
        saved.Entries.Add(new("m_Colors", YamlNode.Seq(false)));
        body.Entries.Add(new("m_SavedProperties", saved));
        var document = new MaterialDocument(body, path);
        document.SetShader(shader);
        document._savedRevision = document._revision;
        document._savedText = MaterialSerializer.Write(document);
        return document;
    }

    /// <summary>
    /// シェーダを切り替える。今ある項目は消さない（両方のシェーダが使う色と画像は、値を引き継ぐ）。
    /// 全部の項目を書いてから、<see cref="Changed"/> を 1 回だけ出す。項目ごとに出すと、途中の形がランタイムへ送られるため。
    /// </summary>
    public void SetShader(ShaderChange change)
    {
        ArgumentNullException.ThrowIfNull(change);
        _batch++;
        try
        {
            var shader = ShaderNode(change.Guid, change.FileId, change.Type);
            var index = _body.Entries.FindIndex(entry => entry.Key == "m_Shader");
            if (index >= 0)
            {
                _body.Entries[index] = new("m_Shader", shader);
            }
            else
            {
                // m_Name のすぐ後ろ（Unity の並び）。無ければ先頭。
                _body.Entries.Insert(_body.Entries.FindIndex(entry => entry.Key == "m_Name") + 1, new("m_Shader", shader));
            }
            foreach (var name in change.Textures.Where(name => FindItem(Section("m_TexEnvs", create: false), name) is null))
            {
                SetTexture(name, MaterialTexture.None);
            }
            foreach (var (name, value) in change.FloatDefaults.Where(pair => FindItem(Section("m_Floats", create: false), pair.Key) is null))
            {
                SetFloat(name, value);
            }
            foreach (var (name, value) in change.ColorDefaults.Where(pair => FindItem(Section("m_Colors", create: false), pair.Key) is null))
            {
                SetColor(name, value);
            }
            foreach (var (name, value) in change.Floats)
            {
                SetFloat(name, value);
            }
        }
        finally
        {
            _batch--;
        }
        Edited();
    }

    /// <summary><c>m_Shader</c> の固定 GUID。無ければ null。</summary>
    public string? ShaderGuid => _body.Get("m_Shader")?.GetText("guid");

    /// <summary>float のプロパティ。無ければ Lit か Soft Particles の既定値（それも無ければ 0）。</summary>
    public float GetFloat(string name)
    {
        if (FindItem(Section("m_Floats", create: false), name)?.Entries[0].Value is { Kind: YamlNodeKind.Scalar } node
            && float.TryParse(node.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value))
        {
            return value;
        }
        return LitMaterialProperties.FloatDefaults.TryGetValue(name, out var fallback)
            || ParticlesUnlitProperties.SoftParticlesDefaults.TryGetValue(name, out fallback) ? fallback : 0f;
    }

    public MaterialColor GetColor(string name)
    {
        if (FindItem(Section("m_Colors", create: false), name)?.Entries[0].Value is { Kind: YamlNodeKind.Map } node)
        {
            return new MaterialColor(Channel(node, "r"), Channel(node, "g"), Channel(node, "b"), Channel(node, "a"));
        }
        return LitMaterialProperties.ColorDefaults.TryGetValue(name, out var fallback) ? fallback : new MaterialColor(0, 0, 0, 1);
    }

    public MaterialTexture GetTexture(string name)
    {
        var texture = FindItem(Section("m_TexEnvs", create: false), name)?.Entries[0].Value.Get("m_Texture");
        if (texture is null || texture.GetText("guid") is not { } guid || guid.Length == 0 || guid.All(c => c == '0')
            || !long.TryParse(texture.GetText("fileID"), NumberStyles.Integer, CultureInfo.InvariantCulture, out var fileId))
        {
            return MaterialTexture.None;
        }
        return new MaterialTexture(guid, fileId);
    }

    /// <summary>float を入れる。無ければ足す。編集として数える。</summary>
    public void SetFloat(string name, float value)
    {
        var node = YamlNode.Scalar(FormatFloat(value));
        var section = Section("m_Floats", create: true)!;
        if (FindItem(section, name) is { } item)
        {
            item.Entries[0] = new(name, node);
        }
        else
        {
            section.Items.Add(Item(name, node));
        }
        Edited();
    }

    public void SetColor(string name, MaterialColor value)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("r", YamlNode.Scalar(FormatFloat(value.R))));
        node.Entries.Add(new("g", YamlNode.Scalar(FormatFloat(value.G))));
        node.Entries.Add(new("b", YamlNode.Scalar(FormatFloat(value.B))));
        node.Entries.Add(new("a", YamlNode.Scalar(FormatFloat(value.A))));
        var section = Section("m_Colors", create: true)!;
        if (FindItem(section, name) is { } item)
        {
            item.Entries[0] = new(name, node);
        }
        else
        {
            section.Items.Add(Item(name, node));
        }
        Edited();
    }

    /// <summary>テクスチャを入れる（<see cref="MaterialTexture.None"/> で外す）。拡大と位置は、あるものを残す。</summary>
    public void SetTexture(string name, MaterialTexture value)
    {
        var reference = YamlNode.Map(true);
        reference.Entries.Add(new("fileID", YamlNode.Scalar(value.IsNone ? "0" : value.FileId.ToString(CultureInfo.InvariantCulture))));
        if (!value.IsNone)
        {
            reference.Entries.Add(new("guid", YamlNode.Scalar(value.Guid!)));
            reference.Entries.Add(new("type", YamlNode.Scalar("3")));
        }
        var section = Section("m_TexEnvs", create: true)!;
        if (FindItem(section, name) is { } item)
        {
            var env = item.Entries[0].Value;
            var index = env.Entries.FindIndex(entry => entry.Key == "m_Texture");
            if (index >= 0)
            {
                env.Entries[index] = new("m_Texture", reference);
            }
            else
            {
                env.Entries.Insert(0, new("m_Texture", reference));
            }
        }
        else
        {
            var env = YamlNode.Map(false);
            env.Entries.Add(new("m_Texture", reference));
            env.Entries.Add(new("m_Scale", Vector2Node(1, 1)));
            env.Entries.Add(new("m_Offset", Vector2Node(0, 0)));
            section.Items.Add(Item(name, env));
        }
        Edited();
    }

    /// <summary>いまの内容の複製（Undo の前の値）。</summary>
    internal YamlNode Snapshot()
    {
        return Clone(_body);
    }

    /// <summary>内容を、<see cref="Snapshot"/> の複製に戻す。編集として数える。</summary>
    internal void Restore(YamlNode snapshot)
    {
        _body = Clone(snapshot);
        Edited();
    }

    /// <summary>ファイルに書き、未保存の印を消す。</summary>
    /// <exception cref="InvalidOperationException">パスが無い。</exception>
    public void Save()
    {
        var path = Path ?? throw new InvalidOperationException("パスの無い Material は保存できない");
        var text = MaterialSerializer.Write(this);
        var directory = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(path));
        if (!string.IsNullOrEmpty(directory))
        {
            Directory.CreateDirectory(directory);
        }
        // 書きかけのファイルを残さないよう、横に書いてから置き換える。
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, text, new UTF8Encoding(false));
        File.Move(temporary, path, overwrite: true);
        MarkSaved();
        Saved?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>いまの内容を、保存済みとする。</summary>
    internal void MarkSaved()
    {
        var wasDirty = IsDirty;
        _savedRevision = _revision;
        _savedText = MaterialSerializer.Write(this);
        if (wasDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    private void Edited()
    {
        if (_batch > 0)
        {
            return;
        }
        var wasDirty = IsDirty;
        _revision++;
        // 保存した内容へ戻ったときは、未保存でなくなる（Undo で戻した、同じ値を入れ直した）。
        if (IsDirty && _savedText is not null && MaterialSerializer.Write(this) == _savedText)
        {
            _savedRevision = _revision;
        }
        Changed?.Invoke(this, EventArgs.Empty);
        if (wasDirty != IsDirty)
        {
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    private YamlNode? Section(string key, bool create)
    {
        var saved = _body.Get("m_SavedProperties");
        if (saved is null)
        {
            if (!create)
            {
                return null;
            }
            saved = YamlNode.Map(false);
            _body.Entries.Add(new("m_SavedProperties", saved));
        }
        var section = saved.Get(key);
        if (section is null && create)
        {
            section = YamlNode.Seq(false);
            saved.Entries.Add(new(key, section));
        }
        return section;
    }

    private static YamlNode? FindItem(YamlNode? section, string name)
    {
        return section?.Items.FirstOrDefault(item => item.Kind == YamlNodeKind.Map && item.Entries.Count == 1 && item.Entries[0].Key == name);
    }

    private static YamlNode Item(string name, YamlNode value)
    {
        var item = YamlNode.Map(false);
        item.Entries.Add(new(name, value));
        return item;
    }

    private static YamlNode ShaderNode(string guid, long fileId, int type)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("fileID", YamlNode.Scalar(fileId.ToString(CultureInfo.InvariantCulture))));
        node.Entries.Add(new("guid", YamlNode.Scalar(guid)));
        node.Entries.Add(new("type", YamlNode.Scalar(type.ToString(CultureInfo.InvariantCulture))));
        return node;
    }

    private static YamlNode Vector2Node(float x, float y)
    {
        var node = YamlNode.Map(true);
        node.Entries.Add(new("x", YamlNode.Scalar(FormatFloat(x))));
        node.Entries.Add(new("y", YamlNode.Scalar(FormatFloat(y))));
        return node;
    }

    private static float Channel(YamlNode node, string key)
    {
        return float.TryParse(node.GetText(key), NumberStyles.Float, CultureInfo.InvariantCulture, out var value) ? value : 0f;
    }

    /// <summary>float の書き方。往復で同じ値に戻る最短の形（1、0.75）。</summary>
    internal static string FormatFloat(float value)
    {
        return value.ToString("R", CultureInfo.InvariantCulture);
    }

    internal static YamlNode Clone(YamlNode node)
    {
        switch (node.Kind)
        {
            case YamlNodeKind.Scalar:
                return YamlNode.Scalar(node.Text, node.Quoted);
            case YamlNodeKind.Map:
            {
                var map = YamlNode.Map(node.Flow);
                map.Entries.AddRange(node.Entries.Select(entry => new KeyValuePair<string, YamlNode>(entry.Key, Clone(entry.Value))));
                return map;
            }
            default:
            {
                var seq = YamlNode.Seq(node.Flow);
                seq.Items.AddRange(node.Items.Select(Clone));
                return seq;
            }
        }
    }
}
