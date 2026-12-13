using System.Text;
using System.Text.Json;

namespace SDEngine.Editor.Core.Assets;

/// <summary>上書きの値が 1 つ変わった（Undo、Redo を含む）。<see cref="Value"/> は、上書きを外したときは既定値。</summary>
public sealed class VrmMaterialValueChangedEventArgs(int materialIndex, string key, float[] value) : EventArgs
{
    public int MaterialIndex { get; } = materialIndex;

    public string Key { get; } = key;

    public float[] Value { get; } = value;

    /// <summary>テクスチャの項目が変わったときの印（<see cref="Value"/> は空）。</summary>
    public bool IsTexture { get; init; }

    /// <summary>テクスチャの上書きの GUID。上書きを外したときは null。</summary>
    public string? TextureGuid { get; init; }
}

/// <summary>
/// VRM のマテリアルの上書き。値は <c>.vrm</c> の glb の JSON（VRMC_materials_mtoon）の既定値の上に、横の <c>.meta</c> の
/// <c>vrmMaterialOverrides</c> を重ねて読む。編集はメモリに入れ、保存で <c>.meta</c> だけを書く（<c>.vrm</c> は書き換えない）。
/// キーは VRMC_materials_mtoon / glTF の項目名。数値は 1 要素、色は r、g、b、a の 4 要素、bool は 0 か 1、列挙は整数。
/// </summary>
public sealed class VrmMaterialOverrides : ISavableAsset
{
    private static readonly Dictionary<string, float[]> Fallbacks = new()
    {
        ["alphaMode"] = [0f], ["alphaCutoff"] = [0.5f], ["doubleSided"] = [0f], ["transparentWithZWrite"] = [0f], ["renderQueueOffsetNumber"] = [0f],
        ["baseColorFactor"] = [1f, 1f, 1f, 1f], ["shadeColorFactor"] = [0f, 0f, 0f, 1f], ["shadingShiftFactor"] = [0f], ["shadingToonyFactor"] = [0.9f],
        ["giEqualizationFactor"] = [0.9f], ["emissiveFactor"] = [0f, 0f, 0f, 1f], ["matcapFactor"] = [1f, 1f, 1f, 1f],
        ["parametricRimColorFactor"] = [0f, 0f, 0f, 1f], ["parametricRimFresnelPowerFactor"] = [5f], ["parametricRimLiftFactor"] = [0f],
        ["rimLightingMixFactor"] = [1f], ["outlineWidthMode"] = [0f], ["outlineWidthFactor"] = [0f], ["outlineColorFactor"] = [0f, 0f, 0f, 1f],
        ["outlineLightingMixFactor"] = [1f],
    };

    private readonly string _vrmPath;
    private readonly string _metaPath;
    private readonly DirtyAssetTracker? _tracker;
    private readonly Dictionary<int, Dictionary<string, float[]>> _overrides = [];
    private readonly Dictionary<int, Dictionary<string, float[]>> _glbValues = [];
    private readonly Dictionary<int, Dictionary<string, string>> _textures = [];
    private readonly Dictionary<int, Dictionary<string, string>> _textureOverrides = [];
    private readonly List<string> _names = [];
    private MetaFile? _meta;
    private bool _dirty;

    public VrmMaterialOverrides(string vrmFullPath, DirtyAssetTracker? tracker = null)
    {
        _vrmPath = vrmFullPath;
        _metaPath = vrmFullPath + MetaFile.MetaExtension;
        _tracker = tracker;
        if (File.Exists(_metaPath))
        {
            try
            {
                _meta = MetaFile.Read(File.ReadAllText(_metaPath));
                foreach (var item in _meta.VrmMaterialOverrides)
                {
                    _overrides[item.MaterialIndex] = new Dictionary<string, float[]>(item.Values);
                    _textureOverrides[item.MaterialIndex] = new Dictionary<string, string>(item.Textures ?? new Dictionary<string, string>());
                }
            }
            catch (MetaFileException)
            {
                _meta = null;
            }
        }
        ReadGlb();
        tracker?.Register(this);
    }

    public string Name => Path.GetFileName(_vrmPath);

    public bool IsDirty => _dirty;

    public event EventHandler? DirtyChanged;

    public event EventHandler<VrmMaterialValueChangedEventArgs>? ValueChanged;

    /// <summary><c>.vrm</c> の GUID（DocPatch の宛先）。<c>.meta</c> が無ければ null。</summary>
    public string? Guid => _meta?.Guid.ToString();

    public int MaterialCount => _names.Count;

    public string MaterialName(int index) => index >= 0 && index < _names.Count ? _names[index] : $"Material {index}";

    /// <summary>上書き、無ければ glb の値、それも無ければ MToon の既定値。</summary>
    public float[] Get(int materialIndex, string key)
    {
        if (_overrides.TryGetValue(materialIndex, out var set) && set.TryGetValue(key, out var value))
        {
            return value;
        }
        return DefaultOf(materialIndex, key);
    }

    public float[] DefaultOf(int materialIndex, string key)
    {
        if (_glbValues.TryGetValue(materialIndex, out var glb) && glb.TryGetValue(key, out var value))
        {
            return value;
        }
        return Fallbacks.TryGetValue(key, out var fallback) ? fallback : [0f];
    }

    public bool IsOverridden(int materialIndex, string key) => _overrides.TryGetValue(materialIndex, out var set) && set.ContainsKey(key);

    /// <summary>テクスチャの上書きの GUID。上書きが無ければ null。</summary>
    public string? GetTextureGuid(int materialIndex, string key)
        => _textureOverrides.TryGetValue(materialIndex, out var set) && set.TryGetValue(key, out var guid) ? guid : null;

    /// <summary>テクスチャ行の文字（上書きがあればその GUID、無ければ glb のテクスチャの番号、それも無ければ None）。</summary>
    public string TextureText(int materialIndex, string key)
    {
        if (GetTextureGuid(materialIndex, key) is { } overrideGuid)
        {
            return overrideGuid;
        }
        return _textures.TryGetValue(materialIndex, out var set) && set.TryGetValue(key, out var text) ? text : "None";
    }

    /// <summary>値を上書きする。既定値と同じ値にしても上書きとして残す（外すのは <see cref="Unset"/>）。</summary>
    public void Set(int materialIndex, string key, float[] value)
    {
        if (!_overrides.TryGetValue(materialIndex, out var set))
        {
            set = [];
            _overrides[materialIndex] = set;
        }
        set[key] = value;
        MarkChanged(materialIndex, key, value);
    }

    /// <summary>上書きを外し、既定値に戻す（Undo が、上書きが無かった値を戻すのに使う）。</summary>
    public void Unset(int materialIndex, string key)
    {
        if (_overrides.TryGetValue(materialIndex, out var set) && set.Remove(key))
        {
            MarkChanged(materialIndex, key, DefaultOf(materialIndex, key));
        }
    }

    /// <summary>テクスチャを GUID の参照で上書きする。</summary>
    public void SetTexture(int materialIndex, string key, string guid)
    {
        if (!_textureOverrides.TryGetValue(materialIndex, out var set))
        {
            set = [];
            _textureOverrides[materialIndex] = set;
        }
        set[key] = guid;
        MarkChanged(materialIndex, key, [], isTexture: true, textureGuid: guid);
    }

    /// <summary>テクスチャの上書きを外す。</summary>
    public void UnsetTexture(int materialIndex, string key)
    {
        if (_textureOverrides.TryGetValue(materialIndex, out var set) && set.Remove(key))
        {
            MarkChanged(materialIndex, key, [], isTexture: true, textureGuid: null);
        }
    }

    private void MarkChanged(int materialIndex, string key, float[] value, bool isTexture = false, string? textureGuid = null)
    {
        if (!_dirty)
        {
            _dirty = true;
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
        ValueChanged?.Invoke(this, new VrmMaterialValueChangedEventArgs(materialIndex, key, value) { IsTexture = isTexture, TextureGuid = textureGuid });
    }

    /// <summary><c>.meta</c> だけを書く。<c>.meta</c> が無い、または読めないときは、失われる編集を黙って捨てず、
    /// <see cref="IOException"/> を投げて未保存のまま残す。未保存の印は、書けたあとだけ外す。</summary>
    public void Save()
    {
        if (_meta is null)
        {
            throw new IOException($"{Path.GetFileName(_metaPath)} が無いか読めないので、マテリアルの上書きを保存できない。");
        }
        var next = WithOverrides(_meta);
        File.WriteAllText(_metaPath, next.Write(), new UTF8Encoding(false));
        _meta = next;
        if (_dirty)
        {
            _dirty = false;
            DirtyChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    /// <summary>今の上書きを入れた <c>.meta</c> の中身（保存するものと同じ）。<c>.meta</c> が無いか読めないときは null。</summary>
    public string? MetaText() => _meta is null ? null : WithOverrides(_meta).Write();

    private MetaFile WithOverrides(MetaFile meta)
    {
        var items = _overrides.Keys.Union(_textureOverrides.Keys).Order().Select(index => new MetaVrmMaterialOverride(
            index,
            _overrides.TryGetValue(index, out var values) ? values : [],
            _textureOverrides.TryGetValue(index, out var textures) ? textures : []));
        return meta.WithVrmMaterialOverrides(items);
    }

    // glb の JSON チャンクを読み、マテリアルの名前、既定値、テクスチャの番号を取る。読めなければ既定値だけで動く。
    private void ReadGlb()
    {
        try
        {
            using var stream = File.OpenRead(_vrmPath);
            Span<byte> header = stackalloc byte[20];
            if (stream.Read(header) < 20 || BitConverter.ToUInt32(header) != 0x46546C67u || BitConverter.ToUInt32(header[16..]) != 0x4E4F534Au)
            {
                return;
            }
            var json = new byte[BitConverter.ToUInt32(header[12..])];
            stream.ReadExactly(json);
            using var document = JsonDocument.Parse(json);
            if (!document.RootElement.TryGetProperty("materials", out var materials))
            {
                return;
            }
            var index = 0;
            foreach (var material in materials.EnumerateArray())
            {
                _names.Add(material.TryGetProperty("name", out var name) ? name.GetString() ?? $"Material {index}" : $"Material {index}");
                ReadMaterial(index++, material);
            }
        }
        catch (Exception exception) when (exception is IOException or JsonException or UnauthorizedAccessException or InvalidOperationException)
        {
            System.Diagnostics.Trace.TraceWarning($"VRM の glb を読めない: {exception.Message}");
        }
    }

    private void ReadMaterial(int index, JsonElement material)
    {
        var values = new Dictionary<string, float[]>();
        var textures = new Dictionary<string, string>();
        _glbValues[index] = values;
        _textures[index] = textures;
        if (material.TryGetProperty("alphaMode", out var alpha))
        {
            values["alphaMode"] = [alpha.GetString() switch { "MASK" => 1f, "BLEND" => 2f, _ => 0f }];
        }
        Number(material, "alphaCutoff", values);
        Flag(material, "doubleSided", values);
        Color(material, "emissiveFactor", values);
        TextureOf(material, "normalTexture", "normalTexture", textures);
        TextureOf(material, "emissiveTexture", "emissiveTexture", textures);
        if (material.TryGetProperty("pbrMetallicRoughness", out var pbr))
        {
            Color(pbr, "baseColorFactor", values);
            TextureOf(pbr, "baseColorTexture", "baseColorTexture", textures);
        }
        if (!material.TryGetProperty("extensions", out var extensions) || !extensions.TryGetProperty("VRMC_materials_mtoon", out var mtoon))
        {
            return;
        }
        if (mtoon.TryGetProperty("transparentWithZWrite", out _))
        {
            Flag(mtoon, "transparentWithZWrite", values);
        }
        Number(mtoon, "renderQueueOffsetNumber", values);
        foreach (var key in new[] { "shadingShiftFactor", "shadingToonyFactor", "giEqualizationFactor", "parametricRimFresnelPowerFactor", "parametricRimLiftFactor",
                     "rimLightingMixFactor", "outlineWidthFactor", "outlineLightingMixFactor" })
        {
            Number(mtoon, key, values);
        }
        foreach (var key in new[] { "shadeColorFactor", "matcapFactor", "parametricRimColorFactor", "outlineColorFactor" })
        {
            Color(mtoon, key, values);
        }
        if (mtoon.TryGetProperty("outlineWidthMode", out var mode))
        {
            values["outlineWidthMode"] = [mode.GetString() switch { "worldCoordinates" => 1f, "screenCoordinates" => 2f, _ => 0f }];
        }
        foreach (var key in new[] { "shadeMultiplyTexture", "shadingShiftTexture", "matcapTexture", "rimMultiplyTexture", "outlineWidthMultiplyTexture" })
        {
            TextureOf(mtoon, key, key, textures);
        }
    }

    private static void Number(JsonElement owner, string key, Dictionary<string, float[]> values)
    {
        if (owner.TryGetProperty(key, out var element) && element.ValueKind == JsonValueKind.Number)
        {
            values[key] = [element.GetSingle()];
        }
    }

    private static void Flag(JsonElement owner, string key, Dictionary<string, float[]> values)
    {
        if (owner.TryGetProperty(key, out var element) && element.ValueKind is JsonValueKind.True or JsonValueKind.False)
        {
            values[key] = [element.GetBoolean() ? 1f : 0f];
        }
    }

    private static void Color(JsonElement owner, string key, Dictionary<string, float[]> values)
    {
        if (owner.TryGetProperty(key, out var element) && element.ValueKind == JsonValueKind.Array)
        {
            var color = new float[] { 0f, 0f, 0f, 1f };
            var i = 0;
            foreach (var component in element.EnumerateArray().Take(4))
            {
                color[i++] = component.GetSingle();
            }
            values[key] = color;
        }
    }

    private static void TextureOf(JsonElement owner, string property, string key, Dictionary<string, string> textures)
    {
        if (owner.TryGetProperty(property, out var info) && info.TryGetProperty("index", out var index))
        {
            textures[key] = $"Texture #{index.GetInt32()}";
        }
    }
}
