using System.Globalization;
using System.Text;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>サブアセット（メッシュ、マテリアル、テクスチャなど）の 1 行。<c>.meta</c> のインポータの <c>subAssets</c> の表に持つ。</summary>
public sealed record MetaSubAsset(string Type, string Name, long FileId);

/// <summary>VRM のマテリアル 1 つの上書き。値は数値なら 1 要素、色なら r、g、b、a の 4 要素。</summary>
public sealed record MetaVrmMaterialOverride(int MaterialIndex, IReadOnlyDictionary<string, float[]> Values, IReadOnlyDictionary<string, string>? Textures = null);

/// <summary><c>.meta</c> が読めない。</summary>
public sealed class MetaFileException : Exception
{
    public MetaFileException(string message)
        : base(message)
    {
    }

    public MetaFileException(string message, Exception inner)
        : base(message, inner)
    {
    }
}

/// <summary>
/// アセットのサイドカー <c>.meta</c>（YAML）。<c>fileFormatVersion</c>、<c>guid</c>、
/// インポータの欄（<c>TextureImporter</c>、<c>ModelImporter</c>、<c>DefaultImporter</c>、<c>NativeFormatImporter</c>）を持つ。
/// 書くのはエディタだけで、書き方は YAML のブロック形式（入れ子のマップ、スカラー、単純な列だけ）。
/// インポータの欄の、ここが知らない設定は、そのまま持って書き戻す（利用者が <c>.meta</c> を直接書き換えるため）。
/// </summary>
public sealed class MetaFile
{
    /// <summary>Unity の今の <c>.meta</c> と同じ版。</summary>
    public const int CurrentFileFormatVersion = 2;

    public const string MetaExtension = ".meta";

    public const string TextureImporter = "TextureImporter";
    public const string ModelImporter = "ModelImporter";
    public const string DefaultImporter = "DefaultImporter";
    public const string NativeFormatImporter = "NativeFormatImporter";
    public const string PrefabImporter = "PrefabImporter";
    public const string TrueTypeFontImporter = "TrueTypeFontImporter";
    public const string AudioImporter = "AudioImporter";

    private const string FileFormatVersionKey = "fileFormatVersion";
    private const string GuidKey = "guid";
    private const string MainObjectFileIdKey = "mainObjectFileID";
    private const string SubAssetsKey = "subAssets";

    /// <summary>
    /// 拡張子ごとの、インポータの名前と、新しく作るときの設定。対応は表に 1 行足すだけで増やせる。
    /// FBX と <c>.vrma</c> も ModelImporter。VRM は ModelImporter で、MToon の上書きの値はこの欄に足す。
    /// </summary>
    private static readonly Dictionary<string, (string Importer, Func<List<KeyValuePair<string, YamlNode>>> Defaults)> ByExtension =
        new(StringComparer.OrdinalIgnoreCase)
        {
            [".scene"] = (DefaultImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".prefab"] = (PrefabImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".volumeprofile"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(11400000))]),
            [".mat"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(2100000))]),
            [".renderpipeline"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(11400000))]),
            // .asset はプロジェクトの設定（入力、物理、書き出すシーンの一覧、会社名と製品名）だけで、主のオブジェクトは Unity の InputManager などと同じ &1。
            [".asset"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(1))]),
            [".physicMaterial"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(PhysicsMaterialSerializer.MainFileId))]),
            [".controller"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(AnimatorControllerSerializer.ControllerFileId))]),
            [".mixer"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(AudioMixerSerializer.ControllerFileId))]),
            [".mask"] = (NativeFormatImporter, () => [Entry(MainObjectFileIdKey, Number(AvatarMaskSerializer.MainFileId))]),
            [".png"] = (TextureImporter, TextureDefaults),
            [".dds"] = (TextureImporter, TextureDefaults),
            [".gltf"] = (ModelImporter, ModelDefaults),
            [".glb"] = (ModelImporter, ModelDefaults),
            [".fbx"] = (ModelImporter, ModelDefaults),
            [".vrm"] = (ModelImporter, ModelDefaults),
            [".vrma"] = (ModelImporter, ModelDefaults),
            // スクリプトのファイル。取り込みの設定は無く、GUID だけが要る（シーンが .h を GUID で指す）。
            [".cpp"] = (DefaultImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".h"] = (DefaultImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".asmdef"] = (DefaultImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            // 何本も入った .ttc は載せない。1 つのファイルが 1 つのフォントである形だけを扱う。
            [".ttf"] = (TrueTypeFontImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".otf"] = (TrueTypeFontImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            // 音の読み込みの設定は、まだ持たない。
            [".wav"] = (AudioImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".ogg"] = (AudioImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".mp3"] = (AudioImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
            [".flac"] = (AudioImporter, () => [Entry("userData", YamlNode.Scalar(string.Empty, quoted: true))]),
        };

    private readonly YamlNode _importerBody;

    private MetaFile(int fileFormatVersion, AssetGuid guid, string importerName, YamlNode importerBody)
    {
        FileFormatVersion = fileFormatVersion;
        Guid = guid;
        ImporterName = importerName;
        _importerBody = importerBody;
    }

    public int FileFormatVersion { get; }

    public AssetGuid Guid { get; }

    /// <summary>インポータの欄の名前。欄が無いときは空。</summary>
    public string ImporterName { get; }

    /// <summary>NativeFormatImporter の <c>mainObjectFileID</c>。無いとき null。</summary>
    public long? MainObjectFileId =>
        _importerBody.GetText(MainObjectFileIdKey) is { } text && long.TryParse(text, CultureInfo.InvariantCulture, out var id) ? id : null;

    /// <summary>ModelImporter のサブアセットの表。無いときは空。type、name、fileID が揃っていない要素は飛ばす（数は <see cref="InvalidSubAssetCount"/>）。</summary>
    public IReadOnlyList<MetaSubAsset> SubAssets => ReadSubAssets(out _);

    /// <summary>
    /// <c>subAssets</c> の要素のうち、type、name、fileID が揃っておらず、表から飛ばしたものの数。C++ の <c>ReadMetaFile</c> は
    /// この要素のある <c>.meta</c> を読めないものとして扱うので、<see cref="AssetDatabase"/> は 1 つ以上あれば警告を出す。
    /// </summary>
    public int InvalidSubAssetCount
    {
        get
        {
            ReadSubAssets(out var invalid);
            return invalid;
        }
    }

    private List<MetaSubAsset> ReadSubAssets(out int invalid)
    {
        invalid = 0;
        var result = new List<MetaSubAsset>();
        if (_importerBody.Get(SubAssetsKey) is { Kind: YamlNodeKind.Seq } seq)
        {
            foreach (var item in seq.Items)
            {
                if (item.Kind == YamlNodeKind.Map && item.GetText("type") is { } type && item.GetText("name") is { } name
                    && item.GetText("fileID") is { } text && long.TryParse(text, CultureInfo.InvariantCulture, out var fileId))
                {
                    result.Add(new MetaSubAsset(type, name, fileId));
                }
                else
                {
                    invalid++;
                }
            }
        }
        return result;
    }

    /// <summary>この拡張子のファイルが <c>.meta</c> を持つか。</summary>
    public static bool IsSupported(string path)
    {
        return ByExtension.ContainsKey(Path.GetExtension(path));
    }

    /// <summary>
    /// 新しい GUID の <c>.meta</c> を作る。インポータは拡張子で決まる。対象の拡張子でなければ null。
    /// </summary>
    public static MetaFile? CreateFor(string assetPath, AssetGuid guid)
    {
        if (!ByExtension.TryGetValue(Path.GetExtension(assetPath), out var entry))
        {
            return null;
        }
        var body = YamlNode.Map(flow: false);
        body.Entries.AddRange(entry.Defaults());
        return new MetaFile(CurrentFileFormatVersion, guid, entry.Importer, body);
    }

    /// <summary>GUID だけを替えた同じ中身（GUID が重なったときの振り直し）。</summary>
    public MetaFile WithGuid(AssetGuid guid)
    {
        return new MetaFile(FileFormatVersion, guid, ImporterName, _importerBody);
    }

    private const string VrmOverridesKey = "vrmMaterialOverrides";
    private static readonly string[] ColorComponents = ["r", "g", "b", "a"];

    /// <summary>VRM のマテリアルの上書き（<c>vrmMaterialOverrides</c>）。形が違う要素は飛ばす。</summary>
    public IReadOnlyList<MetaVrmMaterialOverride> VrmMaterialOverrides
    {
        get
        {
            var result = new List<MetaVrmMaterialOverride>();
            if (_importerBody.Get(VrmOverridesKey) is not { Kind: YamlNodeKind.Seq } seq)
            {
                return result;
            }
            foreach (var item in seq.Items)
            {
                if (item.Kind != YamlNodeKind.Map || item.GetText("materialIndex") is not { } indexText
                    || !int.TryParse(indexText, CultureInfo.InvariantCulture, out var index) || item.Get("values") is not { Kind: YamlNodeKind.Map } values)
                {
                    continue;
                }
                var map = new Dictionary<string, float[]>();
                var textures = new Dictionary<string, string>();
                foreach (var (key, node) in values.Entries)
                {
                    if (node.Kind == YamlNodeKind.Map && node.GetText("guid") is { Length: > 0 } textureGuid)
                    {
                        textures[key] = textureGuid;
                    }
                    else if (node.Kind == YamlNodeKind.Map)
                    {
                        var color = new float[4];
                        for (var i = 0; i < 4; i++)
                        {
                            color[i] = node.GetText(ColorComponents[i]) is { } text && float.TryParse(text, CultureInfo.InvariantCulture, out var v) ? v : (i == 3 ? 1f : 0f);
                        }
                        map[key] = color;
                    }
                    else if (float.TryParse(node.Text, CultureInfo.InvariantCulture, out var number))
                    {
                        map[key] = [number];
                    }
                }
                result.Add(new MetaVrmMaterialOverride(index, map, textures));
            }
            return result;
        }
    }

    /// <summary>VRM のマテリアルの上書きを替えた同じ中身（Inspector が保存で書く。<c>.vrm</c> 自体は書き換えない）。</summary>
    public MetaFile WithVrmMaterialOverrides(IEnumerable<MetaVrmMaterialOverride> overrides)
    {
        var body = YamlNode.Map(flow: false);
        body.Entries.AddRange(_importerBody.Entries.Where(entry => entry.Key != VrmOverridesKey));
        var seq = YamlNode.Seq(flow: false);
        foreach (var item in overrides.Where(o => o.Values.Count > 0 || o.Textures is { Count: > 0 }))
        {
            var node = YamlNode.Map(flow: false);
            node.Entries.Add(Entry("materialIndex", Number(item.MaterialIndex)));
            var values = YamlNode.Map(flow: false);
            foreach (var (key, value) in item.Values.OrderBy(pair => pair.Key, StringComparer.Ordinal))
            {
                if (value.Length == 4)
                {
                    var color = YamlNode.Map(flow: true);
                    for (var i = 0; i < 4; i++)
                    {
                        color.Entries.Add(Entry(ColorComponents[i], YamlNode.Scalar(value[i].ToString("R", CultureInfo.InvariantCulture))));
                    }
                    values.Entries.Add(Entry(key, color));
                }
                else
                {
                    values.Entries.Add(Entry(key, YamlNode.Scalar(value[0].ToString("R", CultureInfo.InvariantCulture))));
                }
            }
            foreach (var (key, guid) in (item.Textures ?? new Dictionary<string, string>()).OrderBy(pair => pair.Key, StringComparer.Ordinal))
            {
                // テクスチャの上書きは参照 {fileID: 0, guid, type: 3}。
                var reference = YamlNode.Map(flow: true);
                reference.Entries.Add(Entry("fileID", Number(0)));
                reference.Entries.Add(Entry("guid", YamlNode.Scalar(guid)));
                reference.Entries.Add(Entry("type", Number(3)));
                values.Entries.Add(Entry(key, reference));
            }
            node.Entries.Add(Entry("values", values));
            seq.Items.Add(node);
        }
        if (seq.Items.Count > 0)
        {
            body.Entries.Add(Entry(VrmOverridesKey, seq));
        }
        return new MetaFile(FileFormatVersion, Guid, ImporterName, body);
    }

    /// <summary>サブアセットの表を替えた同じ中身（インポータが書く）。</summary>
    public MetaFile WithSubAssets(IEnumerable<MetaSubAsset> subAssets)
    {
        var body = YamlNode.Map(flow: false);
        body.Entries.AddRange(_importerBody.Entries.Where(entry => entry.Key != SubAssetsKey));
        var seq = YamlNode.Seq(flow: false);
        foreach (var subAsset in subAssets)
        {
            var item = YamlNode.Map(flow: false);
            item.Entries.Add(Entry("type", YamlNode.Scalar(subAsset.Type)));
            item.Entries.Add(Entry("name", YamlNode.Scalar(subAsset.Name)));
            item.Entries.Add(Entry("fileID", Number(subAsset.FileId)));
            seq.Items.Add(item);
        }
        body.Entries.Add(Entry(SubAssetsKey, seq));
        return new MetaFile(FileFormatVersion, Guid, ImporterName, body);
    }

    /// <exception cref="MetaFileException">YAML として読めない、<c>guid</c> が無い、または 32 桁の小文字の 16 進数でないとき。</exception>
    public static MetaFile Read(string yaml)
    {
        YamlNode root;
        try
        {
            root = YamlTree.Parse(yaml);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            throw new MetaFileException($".meta が YAML として読めない: {exception.Message}", exception);
        }
        if (root.Kind != YamlNodeKind.Map)
        {
            throw new MetaFileException(".meta の最上位がマップでない");
        }

        var version = root.GetText(FileFormatVersionKey) is { } versionText && int.TryParse(versionText, CultureInfo.InvariantCulture, out var parsed)
            ? parsed
            : throw new MetaFileException("fileFormatVersion が無い、または整数でない");
        if (!AssetGuid.TryParse(root.GetText(GuidKey), out var guid))
        {
            throw new MetaFileException("guid が無い、または 32 桁の小文字の 16 進数でない");
        }

        var importer = root.Entries.FirstOrDefault(entry => entry.Value.Kind == YamlNodeKind.Map);
        return importer.Value is null
            ? new MetaFile(version, guid, string.Empty, YamlNode.Map(flow: false))
            : new MetaFile(version, guid, importer.Key, ToBlockStyle(importer.Value));
    }

    // YamlTree の読み込みは、値がスカラーだけのマップを 1 行（{...}）で書く形にする（シーンの参照やベクトル用）。
    // .meta は Unity と同じブロック形式で書くので、空でないマップはブロックに直す。
    private static YamlNode ToBlockStyle(YamlNode node)
    {
        switch (node.Kind)
        {
            case YamlNodeKind.Map:
                var map = YamlNode.Map(flow: false);
                map.Entries.AddRange(node.Entries.Select(entry => Entry(entry.Key, ToBlockStyle(entry.Value))));
                return map;
            case YamlNodeKind.Seq:
                var seq = YamlNode.Seq(flow: node.Flow);
                seq.Items.AddRange(node.Items.Select(ToBlockStyle));
                return seq;
            default:
                return node;
        }
    }

    /// <summary>YAML の文字列（LF。末尾に改行）。</summary>
    public string Write()
    {
        var root = new List<KeyValuePair<string, YamlNode>>
        {
            Entry(FileFormatVersionKey, Number(FileFormatVersion)),
            Entry(GuidKey, YamlNode.Scalar(Guid.ToString())),
        };
        if (ImporterName.Length > 0)
        {
            root.Add(Entry(ImporterName, _importerBody));
        }
        var builder = new StringBuilder();
        YamlTree.EmitEntries(builder, root, 0);
        return builder.ToString();
    }

    private static KeyValuePair<string, YamlNode> Entry(string key, YamlNode value)
    {
        return new KeyValuePair<string, YamlNode>(key, value);
    }

    private static YamlNode Number(long value)
    {
        return YamlNode.Scalar(value.ToString(CultureInfo.InvariantCulture));
    }

    private static List<KeyValuePair<string, YamlNode>> TextureDefaults()
    {
        return [Entry("sRGBTexture", Number(1)), Entry("generateMipMaps", Number(1))];
    }

    private static List<KeyValuePair<string, YamlNode>> ModelDefaults()
    {
        return [Entry(SubAssetsKey, YamlNode.Seq(flow: true))];
    }
}
