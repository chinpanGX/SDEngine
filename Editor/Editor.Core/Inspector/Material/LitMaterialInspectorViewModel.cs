using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>Material の Inspector の行 1 つ。画面は行の型ごとの DataTemplate で出す。</summary>
public abstract class MaterialRowViewModel : ObservableObject
{
    private protected MaterialRowViewModel(string label, string id)
    {
        Label = label;
        Id = id;
    }

    /// <summary>画面に出す名前（URP の Lit にそろえる）。</summary>
    public string Label { get; }

    /// <summary>UI 自動化の ID の行の名前（<c>Inspector.Material.&lt;Id&gt;</c>）。</summary>
    public string Id { get; }

    public virtual string AutomationId => $"Inspector.Material.{Id}";

    /// <summary>行の有効（共通の行のスタイルが読む）。</summary>
    public bool IsEnabled => true;

    /// <summary>行のツールチップ（共通の行のスタイルが読む）。</summary>
    public string? Tooltip => null;

    /// <summary>Threshold のように、条件のときだけ出す行（<c>visibleIf</c>）。</summary>
    public virtual bool IsVisible => true;

    /// <summary>Material の内容が変わった（Undo、Redo を含む）ので、値を読み直す。</summary>
    internal virtual void Refresh()
    {
        OnPropertyChanged(string.Empty);
    }
}

/// <summary>Shader の行（ドロップダウン）。選択肢は <see cref="MaterialInspectorRegistry"/> の対応表から作る。</summary>
public sealed class ShaderRowViewModel : MaterialRowViewModel
{
    private readonly MaterialInspectorViewModelBase _owner;

    internal ShaderRowViewModel(MaterialInspectorViewModelBase owner) : base("Shader", "Shader")
    {
        _owner = owner;
        Choices = MaterialInspectorRegistry.ShaderNames;
    }

    public IReadOnlyList<string> Choices { get; }

    /// <summary>
    /// いまのシェーダの名前。入れると、Material をそのシェーダへ切り替える（Undo 1 回）。
    /// .mat を書けないシェーダ（MToon など）を入れても、何も変えない。
    /// </summary>
    public string SelectedShader
    {
        get => MaterialInspectorRegistry.NameOf(_owner.Document.ShaderGuid) ?? MaterialInspectorRegistry.ShaderNames[0];
        set
        {
            if (value is not null && value != SelectedShader && MaterialInspectorRegistry.ChangeFor(value) is { } change)
            {
                _owner.Apply(change);
            }
            // 切り替えなかったときに、画面の選択を元の名前へ戻す。
            OnPropertyChanged();
        }
    }
}

/// <summary>選択肢の行（Surface Type）。値は選択肢の番号。</summary>
public sealed class MaterialChoiceRowViewModel : MaterialRowViewModel
{
    private readonly MaterialInspectorViewModelBase _owner;
    private readonly string _property;

    internal MaterialChoiceRowViewModel(MaterialInspectorViewModelBase owner, string label, string id, string property, IReadOnlyList<string> choices)
        : base(label, id)
    {
        _owner = owner;
        _property = property;
        Choices = choices;
    }

    public IReadOnlyList<string> Choices { get; }

    public int SelectedIndex
    {
        get => Math.Clamp((int)Math.Round(_owner.Document.GetFloat(_property)), 0, Choices.Count - 1);
        set
        {
            if (value >= 0 && value < Choices.Count && value != SelectedIndex)
            {
                _owner.Apply(new FloatChange(_property, value));
            }
        }
    }
}

/// <summary>チェックの行（Alpha Clipping、Double Sided）。</summary>
public sealed class MaterialToggleRowViewModel : MaterialRowViewModel
{
    private readonly MaterialInspectorViewModelBase _owner;
    private readonly string _property;
    private readonly float _onValue;
    private readonly float _offValue;

    internal MaterialToggleRowViewModel(
        MaterialInspectorViewModelBase owner, string label, string id, string property, float onValue = 1f, float offValue = 0f)
        : base(label, id)
    {
        _owner = owner;
        _property = property;
        _onValue = onValue;
        _offValue = offValue;
    }

    public bool IsChecked
    {
        get => IsOn();
        set
        {
            if (value != IsChecked)
            {
                _owner.Apply(new FloatChange(_property, value ? _onValue : _offValue));
            }
        }
    }

    // _onValue と _offValue の近い方で判定する（Cull は 0 が On、2 が Off）。
    private bool IsOn()
    {
        var current = _owner.Document.GetFloat(_property);
        return Math.Abs(current - _onValue) <= Math.Abs(current - _offValue);
    }
}

/// <summary>スライダーの行（Smoothness、Threshold）。ドラッグは 1 回の Undo にまとめる。</summary>
public sealed class MaterialSliderRowViewModel : MaterialRowViewModel
{
    private readonly MaterialInspectorViewModelBase _owner;
    private readonly string _property;
    private readonly Func<bool>? _visible;

    internal MaterialSliderRowViewModel(
        MaterialInspectorViewModelBase owner, string label, string id, string property, float minimum, float maximum, Func<bool>? visible = null)
        : base(label, id)
    {
        _owner = owner;
        _property = property;
        Minimum = minimum;
        Maximum = maximum;
        _visible = visible;
    }

    public float Minimum { get; }

    public float Maximum { get; }

    public override bool IsVisible => _visible?.Invoke() ?? true;

    public float Value
    {
        get => _owner.Document.GetFloat(_property);
        set
        {
            var clamped = Math.Clamp(value, Minimum, Maximum);
            if (clamped != Value)
            {
                _owner.Apply(new FloatChange(_property, clamped));
            }
        }
    }

    public void BeginDrag() => _owner.BeginDrag($"Set {Label}");

    public void EndDrag() => _owner.EndDrag();
}

/// <summary>
/// テクスチャの欄と、それに添える値の行（Base Map ＋ 色、Metallic Map ＋ 数値、Normal Map ＋ Bump Scale、Occlusion Map ＋ 強さ、Emission ＋ HDR の色）。
/// テクスチャは選択リストかドロップで割り当てる（アセット参照の欄と同じ部品）。
/// </summary>
public sealed class MaterialTextureRowViewModel : MaterialRowViewModel
{
    private readonly MaterialInspectorViewModelBase _owner;
    private readonly string _textureProperty;
    private readonly string? _scalarProperty;
    private readonly string? _colorProperty;

    internal MaterialTextureRowViewModel(
        MaterialInspectorViewModelBase owner, string label, string id, string textureProperty,
        string? scalarProperty = null, float scalarMinimum = 0f, float scalarMaximum = 1f, string? colorProperty = null, bool isHdr = false)
        : base(label, id)
    {
        _owner = owner;
        _textureProperty = textureProperty;
        _scalarProperty = scalarProperty;
        ScalarMinimum = scalarMinimum;
        ScalarMaximum = scalarMaximum;
        _colorProperty = colorProperty;
        IsHdr = isHdr;
    }

    public bool HasScalar => _scalarProperty is not null;

    public bool HasColor => _colorProperty is not null;

    public bool IsHdr { get; }

    public float ScalarMinimum { get; }

    public float ScalarMaximum { get; }

    public string AssetType => LitMaterialProperties.TextureAssetType;

    public float Scalar
    {
        get => _scalarProperty is null ? 0f : _owner.Document.GetFloat(_scalarProperty);
        set
        {
            if (_scalarProperty is not null)
            {
                var clamped = Math.Clamp(value, ScalarMinimum, ScalarMaximum);
                if (clamped != Scalar)
                {
                    _owner.Apply(new FloatChange(_scalarProperty, clamped));
                }
            }
        }
    }

    public MaterialColor Color
    {
        get => _colorProperty is null ? default : _owner.Document.GetColor(_colorProperty);
        set
        {
            if (_colorProperty is not null && value != Color)
            {
                _owner.Apply(new ColorChange(_colorProperty, value));
            }
        }
    }

    /// <summary>色の <c>#RRGGBB</c>（HDR は 0〜1 に収めた表示用）。</summary>
    public string ColorText
    {
        get
        {
            var color = Color;
            return $"#{ToByte(color.R):X2}{ToByte(color.G):X2}{ToByte(color.B):X2}";
        }
        set
        {
            // #RRGGBB を受ける。形が違うときは何もしない（アルファは残す）。HDR の色は、書き換えると 0〜1 に収まる。
            if (value is { Length: 7 } && value[0] == '#'
                && int.TryParse(value.AsSpan(1), System.Globalization.NumberStyles.HexNumber, System.Globalization.CultureInfo.InvariantCulture, out var rgb)
                && value != ColorText)
            {
                var current = Color;
                Color = new MaterialColor(((rgb >> 16) & 0xFF) / 255f, ((rgb >> 8) & 0xFF) / 255f, (rgb & 0xFF) / 255f, current.A);
            }
        }
    }

    public MaterialTexture Texture => _owner.Document.GetTexture(_textureProperty);

    /// <summary>欄の文字。アセットの名前、無ければ「None (Texture2D)」、名前を引けなければ GUID。</summary>
    public string DisplayText
    {
        get
        {
            var texture = Texture;
            if (texture.IsNone)
            {
                return $"None ({AssetType})";
            }
            // .mat の主アセットの fileID（2800000）は、アセットの一覧では 0 の参照。
            var fileId = texture.FileId == MainTextureFileId ? 0 : texture.FileId;
            var reference = new JsonObject { ["guid"] = texture.Guid, ["fileID"] = fileId };
            return _owner.Assets?.FindName(reference) ?? $"Missing ({AssetType})";
        }
    }

    internal const long MainTextureFileId = 2800000;

    /// <summary>割り当てる（None は null）。Undo 1 回。</summary>
    public void Assign(AssetDragData? data)
    {
        var value = data is null
            ? MaterialTexture.None
            : new MaterialTexture(data.Guid.ToString(), data.FileId == AssetDragData.MainAssetFileId ? MainTextureFileId : data.FileId);
        if (value != Texture)
        {
            _owner.Apply(new TextureChange(_textureProperty, value));
        }
    }

    public bool CanAccept(AssetDragData? data)
    {
        return data is not null && data.Accepts(AssetType);
    }

    /// <summary>選択リスト。割り当ては <see cref="Assign"/>。</summary>
    public AssetPickerViewModel CreatePicker()
    {
        return AssetPickerViewModel.ForAssets(AssetType, _owner.Assets, Assign);
    }

    /// <summary>数値のスライダーのドラッグを 1 回の Undo にまとめる。</summary>
    public void BeginDrag() => _owner.BeginDrag($"Set {Label}");

    public void EndDrag() => _owner.EndDrag();

    private static int ToByte(float channel)
    {
        return (int)Math.Round(Math.Clamp(channel, 0f, 1f) * 255f);
    }
}

/// <summary>Surface Options、Surface Inputs のような、見出しと行のまとまり。</summary>
public sealed class MaterialSectionViewModel(string title, string id, IReadOnlyList<MaterialRowViewModel> rows, string prefix = "Inspector.Material")
{
    public string Title { get; } = title;

    public string AutomationId => $"{prefix}.{id}";

    public IReadOnlyList<MaterialRowViewModel> Rows { get; } = rows;
}

/// <summary>
/// Material の Inspector の、シェーダごとの ViewModel の共通部分。ヘッダ、Shader の行、見出しごとの行を持つ。
/// 値の変更は <see cref="SetMaterialPropertyCommand"/> で、Undo に 1 つ積む。スライダーのドラッグは <see cref="BeginDrag"/> から <see cref="EndDrag"/> までを 1 つにまとめる。
/// </summary>
public abstract class MaterialInspectorViewModelBase : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;
    private UndoTransaction? _drag;

    protected MaterialInspectorViewModelBase(MaterialDocument document, UndoStack undo, AssetReferenceCatalog? assets)
    {
        Document = document;
        _undo = undo;
        Assets = assets;
        Shader = new ShaderRowViewModel(this);
        document.Changed += OnDocumentChanged;
    }

    public MaterialDocument Document { get; }

    /// <summary>「Floor_Lit (Material)」。未保存のときは名前のあとに *。</summary>
    public string Header => $"{Document.DisplayName} (Material)";

    internal AssetReferenceCatalog? Assets { get; }

    public ShaderRowViewModel Shader { get; }

    public IReadOnlyList<MaterialSectionViewModel> Sections { get; protected init; } = [];

    /// <summary>いま出す行（Shader、続いて各まとまりの行）。条件付きの行は、条件のときだけ。</summary>
    public IReadOnlyList<MaterialRowViewModel> VisibleRows =>
        [Shader, .. Sections.SelectMany(section => section.Rows).Where(row => row.IsVisible)];

    public void Dispose()
    {
        Document.Changed -= OnDocumentChanged;
    }

    /// <summary>値を変える。ドラッグ中はトランザクションに入れ、そうでなければ Undo に 1 つ積む。</summary>
    internal void Apply(MaterialPropertyChange change)
    {
        var command = new SetMaterialPropertyCommand(Document, change);
        if (_drag is not null)
        {
            _drag.Apply(command);
        }
        else
        {
            _undo.Execute(command);
        }
    }

    internal void BeginDrag(string name)
    {
        _drag?.Dispose();
        _drag = _undo.IsTransactionOpen ? null : _undo.BeginTransaction(name);
    }

    internal void EndDrag()
    {
        var drag = _drag;
        _drag = null;
        drag?.Commit();
    }

    protected virtual void OnDocumentChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(Header));
        Shader.Refresh();
        foreach (var row in Sections.SelectMany(section => section.Rows))
        {
            row.Refresh();
        }
        OnPropertyChanged(nameof(VisibleRows));
    }
}

/// <summary>
/// URP の Lit の Material の Inspector。Shader、Surface Options（Surface Type、Alpha Clipping、Threshold、Double Sided）、
/// Surface Inputs（Base Map、Metallic Map、Smoothness、Normal Map、Occlusion Map、Emission）の順。Threshold は Alpha Clipping が有効のときだけ出す（URP と同じ）。
/// </summary>
public sealed class LitMaterialInspectorViewModel : MaterialInspectorViewModelBase
{
    public LitMaterialInspectorViewModel(MaterialDocument document, UndoStack undo, AssetReferenceCatalog? assets = null)
        : base(document, undo, assets)
    {
        var thresholdVisible = () => document.GetFloat(LitMaterialProperties.AlphaClip) > 0.5f;
        Sections =
        [
            new MaterialSectionViewModel("Surface Options", "SurfaceOptions",
            [
                new MaterialChoiceRowViewModel(this, "Surface Type", "SurfaceType", LitMaterialProperties.Surface, LitMaterialProperties.SurfaceTypes),
                new MaterialToggleRowViewModel(this, "Alpha Clipping", "AlphaClipping", LitMaterialProperties.AlphaClip),
                new MaterialSliderRowViewModel(this, "Threshold", "Threshold", LitMaterialProperties.Cutoff, 0f, 1f, thresholdVisible),
                new MaterialToggleRowViewModel(
                    this, "Double Sided", "DoubleSided", LitMaterialProperties.Cull, LitMaterialProperties.CullOff, LitMaterialProperties.CullBack),
            ]),
            new MaterialSectionViewModel("Surface Inputs", "SurfaceInputs",
            [
                new MaterialTextureRowViewModel(this, "Base Map", "BaseMap", LitMaterialProperties.BaseMap, colorProperty: LitMaterialProperties.BaseColor),
                new MaterialTextureRowViewModel(
                    this, "Metallic Map", "MetallicMap", LitMaterialProperties.MetallicGlossMap, LitMaterialProperties.Metallic),
                new MaterialSliderRowViewModel(this, "Smoothness", "Smoothness", LitMaterialProperties.Smoothness, 0f, 1f),
                new MaterialTextureRowViewModel(
                    this, "Normal Map", "NormalMap", LitMaterialProperties.BumpMap, LitMaterialProperties.BumpScale, 0f, 8f),
                new MaterialTextureRowViewModel(
                    this, "Occlusion Map", "OcclusionMap", LitMaterialProperties.OcclusionMap, LitMaterialProperties.OcclusionStrength),
                new MaterialTextureRowViewModel(
                    this, "Emission", "Emission", LitMaterialProperties.EmissionMap, colorProperty: LitMaterialProperties.EmissionColor, isHdr: true),
            ]),
        ];
    }
}
