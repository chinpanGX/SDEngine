using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>MToon の値 1 つを上書きする（Undo 1 つ）。前に上書きが無かったときは、Undo で上書きを外す。</summary>
[EditorCommand("SetVrmMaterialValue")]
public sealed class SetVrmMaterialValueCommand(VrmMaterialOverrides document, int materialIndex, string key, string name, float[] value) : IUndoableCommand
{
    private float[]? _before;
    private bool _wasOverridden;

    public string Name { get; } = name;

    public void Do()
    {
        _wasOverridden = document.IsOverridden(materialIndex, key);
        _before = document.Get(materialIndex, key);
        document.Set(materialIndex, key, value);
    }

    public void Undo()
    {
        if (_wasOverridden && _before is not null)
        {
            document.Set(materialIndex, key, _before);
        }
        else
        {
            document.Unset(materialIndex, key);
        }
    }
}

/// <summary>MToon のテクスチャを GUID の参照で上書きする（Undo 1 つ）。<c>null</c> は上書きを外す。</summary>
[EditorCommand("SetVrmMaterialTexture")]
public sealed class SetVrmMaterialTextureCommand(VrmMaterialOverrides document, int materialIndex, string key, string name, string? guid) : IUndoableCommand
{
    private string? _before;

    public string Name { get; } = name;

    public void Do()
    {
        _before = document.GetTextureGuid(materialIndex, key);
        Apply(guid);
    }

    public void Undo() => Apply(_before);

    private void Apply(string? target)
    {
        if (target is null)
        {
            document.UnsetTexture(materialIndex, key);
        }
        else
        {
            document.SetTexture(materialIndex, key, target);
        }
    }
}

/// <summary>MToon の行の共通部分。<c>Inspector.MToon.&lt;Id&gt;</c>。</summary>
public abstract class MToonRowViewModel : MaterialRowViewModel
{
    private protected MToonRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(spec.Label, spec.Id)
    {
        Owner = owner;
        Spec = spec;
    }

    internal MToonMaterialInspectorViewModel Owner { get; }

    public MToonRowSpec Spec { get; }

    public override string AutomationId => $"Inspector.MToon.{Id}";

    /// <summary>上書きしている値か（画面で印を付ける用）。</summary>
    public bool IsOverridden => Owner.Document.IsOverridden(Owner.MaterialIndex, Spec.Key);

    /// <summary>この行の（o）の欄に出すテクスチャの文字（読み取り専用）。無い行は null。</summary>
    public string? TextureText => Spec.TextureKey is { } key ? Owner.Document.TextureText(Owner.MaterialIndex, key) : null;

    protected float[] Current => Owner.Document.Get(Owner.MaterialIndex, Spec.Key);

    protected void Write(float[] value) => Owner.Apply(Spec.Key, $"Set {Label}", value);
}

/// <summary>数値の行。ドラッグは 1 回の Undo にまとめる。</summary>
public sealed class MToonSliderRowViewModel : MToonRowViewModel
{
    internal MToonSliderRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(owner, spec)
    {
    }

    public float Minimum => Spec.Minimum;

    public float Maximum => Spec.Maximum;

    public float Value
    {
        get => Current[0];
        set
        {
            var clamped = Math.Clamp(value, Minimum, Maximum);
            if (clamped != Value)
            {
                Write([clamped]);
            }
        }
    }

    public void BeginDrag() => Owner.BeginDrag($"Set {Label}");

    public void EndDrag() => Owner.EndDrag();
}

/// <summary>Shader の行。MToon の固定で、選択肢は 1 つだけ（変えられない）。</summary>
public sealed class MToonShaderRowViewModel : MaterialRowViewModel
{
    internal MToonShaderRowViewModel() : base("Shader", "Shader")
    {
    }

    public override string AutomationId => "Inspector.MToon.Shader";

    /// <summary>選択肢は MToon の 1 つだけ（決めたこと 4。VRM 内は MToon 固定で、行を変えられない）。</summary>
    public IReadOnlyList<string> Choices { get; } = [MToonMaterialProperties.ShaderName];

    public string SelectedShader => MToonMaterialProperties.ShaderName;
}

/// <summary>整数の行（Render Queue Offset）。書くときに丸める。</summary>
public sealed class MToonIntegerRowViewModel : MToonRowViewModel
{
    internal MToonIntegerRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(owner, spec)
    {
    }

    public int Minimum => (int)Spec.Minimum;

    public int Maximum => (int)Spec.Maximum;

    public int Value
    {
        get => (int)Math.Round(Current[0]);
        set
        {
            var clamped = Math.Clamp(value, Minimum, Maximum);
            if (clamped != Value)
            {
                Write([clamped]);
            }
        }
    }
}

/// <summary>チェックの行（値は 0 か 1）。</summary>
public sealed class MToonToggleRowViewModel : MToonRowViewModel
{
    internal MToonToggleRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(owner, spec)
    {
    }

    public bool IsChecked
    {
        get => Current[0] > 0.5f;
        set
        {
            if (value != IsChecked)
            {
                Write([value ? 1f : 0f]);
            }
        }
    }
}

/// <summary>選択肢の行（値は番号）。</summary>
public sealed class MToonChoiceRowViewModel : MToonRowViewModel
{
    internal MToonChoiceRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(owner, spec)
    {
    }

    public IReadOnlyList<string> Choices => Spec.Choices ?? [];

    public int SelectedIndex
    {
        get => Math.Clamp((int)Math.Round(Current[0]), 0, Choices.Count - 1);
        set
        {
            if (value >= 0 && value < Choices.Count && value != SelectedIndex)
            {
                Write([value]);
            }
        }
    }
}

/// <summary>色の行（r、g、b、a の 4 要素）。<c>#RRGGBB</c> で編集し、アルファは残す。</summary>
public sealed class MToonColorRowViewModel : MToonRowViewModel
{
    internal MToonColorRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(owner, spec)
    {
    }

    public float[] Color => Current;

    public string ColorText
    {
        get
        {
            var c = Current;
            return $"#{ToByte(c[0]):X2}{ToByte(c[1]):X2}{ToByte(c[2]):X2}";
        }
        set
        {
            if (value is { Length: 7 } && value[0] == '#'
                && int.TryParse(value.AsSpan(1), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var rgb)
                && !string.Equals(value, ColorText, StringComparison.OrdinalIgnoreCase))
            {
                Write([((rgb >> 16) & 0xFF) / 255f, ((rgb >> 8) & 0xFF) / 255f, (rgb & 0xFF) / 255f, Current[3]]);
            }
        }
    }

    private static int ToByte(float channel) => (int)Math.Round(Math.Clamp(channel, 0f, 1f) * 255f);
}

/// <summary>テクスチャの行。アセット参照の欄。選んだテクスチャの GUID で上書きし、None で外す。</summary>
public sealed class MToonTextRowViewModel : MToonRowViewModel
{
    internal MToonTextRowViewModel(MToonMaterialInspectorViewModel owner, MToonRowSpec spec) : base(owner, spec)
    {
    }

    public string AssetType => LitMaterialProperties.TextureAssetType;

    /// <summary>上書き中のテクスチャの GUID。無ければ null。</summary>
    public string? Guid => Owner.Document.GetTextureGuid(Owner.MaterialIndex, Spec.Key);

    /// <summary>欄の文字。アセットの名前、無ければ「None (Texture2D)」、名前を引けなければ「Missing (Texture2D)」。</summary>
    public string DisplayText => Guid is { } guid
        ? Owner.Assets?.FindName(new JsonObject { ["guid"] = guid, ["fileID"] = 0 }) ?? $"Missing ({AssetType})"
        : $"None ({AssetType})";

    /// <summary>割り当てる（None は null）。Undo 1 回。</summary>
    public void Assign(AssetDragData? data)
    {
        var guid = data?.Guid.ToString();
        if (guid != Guid)
        {
            Owner.ApplyTexture(Spec.Key, guid is null ? $"Clear {Label}" : $"Set {Label}", guid);
        }
    }

    public bool CanAccept(AssetDragData? data) => data is not null && data.Accepts(AssetType);

    /// <summary>選択リスト。割り当ては <see cref="Assign"/>。</summary>
    public AssetPickerViewModel CreatePicker() => AssetPickerViewModel.ForAssets(AssetType, Owner.Assets, Assign);
}

/// <summary>
/// VRM の MToon マテリアルの Inspector。Shader の欄、Rendering、Lighting、Global Illumination、Emission、Rim、Outline の順。テクスチャは各行の（o）に出し、GUID の参照で上書きできる。UV Animation は見出しだけ。
/// 値の変更は <see cref="SetVrmMaterialValueCommand"/> で Undo に 1 つ積み、<see cref="VrmMaterialOverrides"/> に入れる（保存は <c>.meta</c> だけ）。
/// </summary>
public sealed class MToonMaterialInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;
    private UndoTransaction? _drag;

    public MToonMaterialInspectorViewModel(VrmMaterialOverrides document, int materialIndex, UndoStack undo, AssetReferenceCatalog? assets = null)
    {
        Assets = assets;
        Document = document;
        MaterialIndex = materialIndex;
        _undo = undo;
        Sections = [.. MToonMaterialProperties.Sections.Select(section =>
            new MaterialSectionViewModel(section.Title, section.Id, [.. section.Rows.Select(CreateRow)], "Inspector.MToon"))];
        document.ValueChanged += OnValueChanged;
    }

    public VrmMaterialOverrides Document { get; }

    public int MaterialIndex { get; }

    internal AssetReferenceCatalog? Assets { get; }

    public string Header => $"{Document.MaterialName(MaterialIndex)} (Material, MToon)";

    public IReadOnlyList<MaterialSectionViewModel> Sections { get; }

    /// <summary>Shader の欄。MToon の固定で変えられない。</summary>
    public MToonShaderRowViewModel Shader { get; } = new();

    /// <summary>UV Animation は読むだけで描画では使わない。</summary>
    public string UvAnimationNote => "UV Animation (later)";

    public void Dispose()
    {
        Document.ValueChanged -= OnValueChanged;
    }

    private MaterialRowViewModel CreateRow(MToonRowSpec spec) => spec.Kind switch
    {
        MToonRowKind.Choice => new MToonChoiceRowViewModel(this, spec),
        MToonRowKind.Toggle => new MToonToggleRowViewModel(this, spec),
        MToonRowKind.Slider => new MToonSliderRowViewModel(this, spec),
        MToonRowKind.Integer => new MToonIntegerRowViewModel(this, spec),
        MToonRowKind.Color => new MToonColorRowViewModel(this, spec),
        _ => new MToonTextRowViewModel(this, spec),
    };

    internal void Apply(string key, string name, float[] value)
    {
        var command = new SetVrmMaterialValueCommand(Document, MaterialIndex, key, name, value);
        if (_drag is not null)
        {
            _drag.Apply(command);
        }
        else
        {
            _undo.Execute(command);
        }
    }

    internal void ApplyTexture(string key, string name, string? guid)
        => _undo.Execute(new SetVrmMaterialTextureCommand(Document, MaterialIndex, key, name, guid));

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

    private void OnValueChanged(object? sender, VrmMaterialValueChangedEventArgs e)
    {
        if (e.MaterialIndex != MaterialIndex)
        {
            return;
        }
        foreach (var row in Sections.SelectMany(section => section.Rows))
        {
            row.Refresh();
        }
    }
}
