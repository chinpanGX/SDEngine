using System.Collections.ObjectModel;
using System.Globalization;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.RenderPipeline;

/// <summary>Render Pipeline Asset の Inspector の 1 行。変更は 1 回が Undo 1 回。</summary>
public abstract class RenderPipelineAssetRow : ObservableObject
{
    protected RenderPipelineAssetRow(string label, RenderPipelineAssetInspectorViewModel owner)
    {
        Label = label;
        Owner = owner;
    }

    public string Label { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.RenderPipelineAsset.&lt;項目名&gt;</c>。ラベルは <c>.Label</c>）。</summary>
    public string AutomationId => $"Inspector.RenderPipelineAsset.{Label}";

    protected RenderPipelineAssetInspectorViewModel Owner { get; }

    /// <summary>ドキュメントの値が変わったあと、画面の値を読み直す。</summary>
    internal abstract void Refresh();
}

public sealed class RenderPipelineAssetBoolRow(
    string label, RenderPipelineAssetInspectorViewModel owner,
    Func<RenderPipelineAssetValues, bool> get, Func<RenderPipelineAssetValues, bool, RenderPipelineAssetValues> set)
    : RenderPipelineAssetRow(label, owner)
{
    public bool Value
    {
        get => get(Owner.Document.Values);
        set
        {
            if (value != Value)
            {
                Owner.Change(Label, values => set(values, value));
            }
        }
    }

    internal override void Refresh()
    {
        OnPropertyChanged(nameof(Value));
    }
}

/// <summary>選択肢から選ぶ行（列挙、整数の選択肢）。</summary>
public sealed class RenderPipelineAssetChoiceRow(
    string label, RenderPipelineAssetInspectorViewModel owner, IReadOnlyList<string> options,
    Func<RenderPipelineAssetValues, int> getIndex, Func<RenderPipelineAssetValues, int, RenderPipelineAssetValues> setIndex)
    : RenderPipelineAssetRow(label, owner)
{
    public IReadOnlyList<string> Options { get; } = options;

    /// <summary>選んでいる選択肢の番号。ファイルの値が選択肢に無いときは -1。</summary>
    public int SelectedIndex
    {
        get => getIndex(Owner.Document.Values);
        set
        {
            if (value >= 0 && value < Options.Count && value != SelectedIndex)
            {
                Owner.Change(Label, values => setIndex(values, value));
            }
        }
    }

    public string? SelectedOption
    {
        get => SelectedIndex is var index && index >= 0 && index < Options.Count ? Options[index] : null;
        set
        {
            if (value is not null)
            {
                SelectedIndex = Options.ToList().IndexOf(value);
            }
        }
    }

    internal override void Refresh()
    {
        OnPropertyChanged(nameof(SelectedIndex));
        OnPropertyChanged(nameof(SelectedOption));
    }
}

public sealed class RenderPipelineAssetFloatRow(
    string label, RenderPipelineAssetInspectorViewModel owner, float min, float max,
    Func<RenderPipelineAssetValues, float> get, Func<RenderPipelineAssetValues, float, RenderPipelineAssetValues> set)
    : RenderPipelineAssetRow(label, owner)
{
    public float Value
    {
        get => get(Owner.Document.Values);
        set
        {
            var clamped = float.IsFinite(value) ? Math.Clamp(value, min, max) : Value;
            if (clamped != Value)
            {
                Owner.Change(Label, values => set(values, clamped));
            }
            else
            {
                OnPropertyChanged(nameof(Value));
            }
        }
    }

    internal override void Refresh()
    {
        OnPropertyChanged(nameof(Value));
    }
}

/// <summary>アセット参照の行（Default Volume Profile）。ドロップと選択リストで割り当てる。</summary>
public sealed class RenderPipelineAssetReferenceRow : RenderPipelineAssetRow
{
    private readonly AssetReferenceCatalog? _catalog;

    internal RenderPipelineAssetReferenceRow(string label, RenderPipelineAssetInspectorViewModel owner, AssetReferenceCatalog? catalog)
        : base(label, owner)
    {
        _catalog = catalog;
    }

    public string AssetType => AssetTypeResolver.VolumeProfile;

    /// <summary>欄の文字。割り当てがあれば名前（見つからなければ「Missing (Volume Profile)」、引く窓口が無ければ GUID）、無ければ「None (Volume Profile)」。</summary>
    public string DisplayText
    {
        get
        {
            if (Owner.Document.Values.DefaultVolumeProfile is not { } reference)
            {
                return "None (Volume Profile)";
            }
            if (_catalog is null)
            {
                return reference.Guid;
            }
            var found = _catalog.Find(AssetType).FirstOrDefault(candidate =>
                candidate.Data.Guid.ToString() == reference.Guid && candidate.Data.FileId == AssetDragData.MainAssetFileId);
            return found?.Name ?? "Missing (Volume Profile)";
        }
    }

    public bool CanAccept(AssetDragData? data)
    {
        return data is { IsSubAsset: false } && data.Accepts(AssetType);
    }

    public bool Drop(AssetDragData? data)
    {
        if (!CanAccept(data))
        {
            return false;
        }
        Assign(data);
        return true;
    }

    /// <summary>割り当てる（None は null）。Undo 1 回。</summary>
    public void Assign(AssetDragData? data)
    {
        var reference = data is null ? null : new RenderPipelineAssetReference(data.FileId, data.Guid.ToString());
        if (reference == Owner.Document.Values.DefaultVolumeProfile)
        {
            return;
        }
        Owner.Change(Label, values => values with { DefaultVolumeProfile = reference });
    }

    public AssetPickerViewModel CreatePicker()
    {
        return AssetPickerViewModel.ForAssets(AssetType, _catalog, Assign);
    }

    internal override void Refresh()
    {
        OnPropertyChanged(nameof(DisplayText));
    }
}

/// <summary>Renderer Features の一覧と [Add Renderer Feature]。</summary>
public sealed class RenderPipelineAssetFeaturesRow : RenderPipelineAssetRow
{
    /// <summary>足せる Renderer Feature の名前（Renderer Feature が増えたら、ここに足す）。</summary>
    public static readonly IReadOnlyList<string> AvailableFeatures = ["Toon (MToon)", "Surface Cache GI"];

    internal RenderPipelineAssetFeaturesRow(string label, RenderPipelineAssetInspectorViewModel owner)
        : base(label, owner)
    {
        AddCommand = new RelayCommand<string?>(Add);
        RemoveCommand = new RelayCommand<string?>(Remove);
        Rebuild();
    }

    public ObservableCollection<RenderPipelineAssetFeatureItem> Features { get; } = [];

    /// <summary>まだ足していない Renderer Feature の名前。</summary>
    public IReadOnlyList<string> AddableFeatures => [.. AvailableFeatures.Where(name => !Contains(name))];

    public string AddAutomationId => $"{AutomationId}.Add";

    /// <summary>引数は足す Renderer Feature の名前。</summary>
    public ICommand AddCommand { get; }

    public ICommand RemoveCommand { get; }

    public void Add(string? name)
    {
        if (name is null || Contains(name))
        {
            return;
        }
        Owner.Change("Add Renderer Feature", values => values with { RendererFeatures = [.. values.RendererFeatures, new RendererFeature(name)] });
    }

    public void Remove(string? name)
    {
        if (name is null || !Contains(name))
        {
            return;
        }
        Owner.Change("Remove Renderer Feature", values => values with { RendererFeatures = [.. values.RendererFeatures.Where(f => f.Name != name)] });
    }

    /// <summary>Renderer Feature の有効の印を変える（D-EDT-41）。1 回の切り替えが Undo 1 回。</summary>
    public void SetEnabled(string name, bool enabled)
    {
        if (Owner.Document.Values.RendererFeatures.FirstOrDefault(f => f.Name == name) is not { } feature || feature.Enabled == enabled)
        {
            return;
        }
        Owner.Change("Enable Renderer Feature", values => values with
        {
            RendererFeatures = [.. values.RendererFeatures.Select(f => f.Name == name ? f with { Enabled = enabled } : f)],
        });
    }

    private bool Contains(string name)
    {
        return Features.Any(f => f.Name == name);
    }

    internal override void Refresh()
    {
        Rebuild();
    }

    private void Rebuild()
    {
        Features.Clear();
        foreach (var feature in Owner.Document.Values.RendererFeatures)
        {
            Features.Add(new RenderPipelineAssetFeatureItem(this, feature.Name, feature.Enabled));
        }
        OnPropertyChanged(nameof(AddableFeatures));
    }
}

/// <summary>Renderer Features の 1 項目（名前と、有効のチェック。D-EDT-41）。</summary>
public sealed class RenderPipelineAssetFeatureItem
{
    private readonly RenderPipelineAssetFeaturesRow row;
    private bool enabled;

    internal RenderPipelineAssetFeatureItem(RenderPipelineAssetFeaturesRow row, string name, bool enabled)
    {
        this.row = row;
        Name = name;
        this.enabled = enabled;
    }

    public string Name { get; }

    public string AutomationId => $"{row.AutomationId}.{Name}";

    public string EnabledAutomationId => $"{AutomationId}.Enabled";

    /// <summary>チェックの値。変えると文書を書き換え、一覧は作り直される。</summary>
    public bool Enabled
    {
        get => enabled;
        set
        {
            if (enabled == value)
            {
                return;
            }
            enabled = value;
            row.SetEnabled(Name, value);
        }
    }
}

/// <summary>Upscaler Priority の 1 項目（並びの位置と、上下の移動）。</summary>
public sealed class RenderPipelineAssetUpscalerItem
{
    internal RenderPipelineAssetUpscalerItem(string name, string automationId, bool canMoveUp, bool canMoveDown, ICommand moveUpCommand, ICommand moveDownCommand)
    {
        Name = name;
        AutomationId = automationId;
        CanMoveUp = canMoveUp;
        CanMoveDown = canMoveDown;
        MoveUpCommand = moveUpCommand;
        MoveDownCommand = moveDownCommand;
    }

    public string Name { get; }

    public string AutomationId { get; }

    public bool CanMoveUp { get; }

    public bool CanMoveDown { get; }

    public ICommand MoveUpCommand { get; }

    public ICommand MoveDownCommand { get; }
}

/// <summary>Upscaler Priority（アップスケーラの優先順位）。上下のボタンで並べ替え、1 回の移動が Undo 1 回。</summary>
public sealed class RenderPipelineAssetUpscalerPriorityRow : RenderPipelineAssetRow
{
    internal RenderPipelineAssetUpscalerPriorityRow(string label, RenderPipelineAssetInspectorViewModel owner)
        : base(label, owner)
    {
        Rebuild();
    }

    public ObservableCollection<RenderPipelineAssetUpscalerItem> Items { get; } = [];

    /// <summary>並びの index 番目を 1 つ前へ移す。先頭や範囲の外では何もしない。</summary>
    public void MoveUp(int index)
    {
        Swap(index - 1, index);
    }

    /// <summary>並びの index 番目を 1 つ後ろへ移す。末尾や範囲の外では何もしない。</summary>
    public void MoveDown(int index)
    {
        Swap(index, index + 1);
    }

    private void Swap(int first, int second)
    {
        if (first < 0 || second >= Owner.Document.Values.UpscalerPriority.Count)
        {
            return;
        }
        Owner.Change("Upscaler Priority", values =>
        {
            var order = values.UpscalerPriority.ToArray();
            (order[first], order[second]) = (order[second], order[first]);
            return values with { UpscalerPriority = order };
        });
    }

    internal override void Refresh()
    {
        Rebuild();
    }

    private void Rebuild()
    {
        Items.Clear();
        var priority = Owner.Document.Values.UpscalerPriority;
        for (var i = 0; i < priority.Count; i++)
        {
            var index = i;
            var kind = priority[i];
            var name = kind >= 0 && kind < RenderPipelineAssetOptions.Upscalers.Count ? RenderPipelineAssetOptions.Upscalers[kind] : kind.ToString(CultureInfo.InvariantCulture);
            Items.Add(new RenderPipelineAssetUpscalerItem(name, $"{AutomationId}.{name}", i > 0, i < priority.Count - 1,
                new RelayCommand(() => MoveUp(index)), new RelayCommand(() => MoveDown(index))));
        }
    }
}

/// <summary>見出しと、その下の行。</summary>
public sealed record RenderPipelineAssetSection(string Name, IReadOnlyList<RenderPipelineAssetRow> Rows)
{
    public string AutomationId => $"Inspector.RenderPipelineAsset.Section.{Name}";
}

/// <summary>
/// Render Pipeline Asset の Inspector。節の並びは Rendering、Quality、Shadows、Post-processing、Volumes、Toon、Renderer Features。
/// 値の変更は <see cref="RenderPipelineAssetCommands"/> で Undo 1 回。項目は節の一覧に足すだけで増やせる。
/// </summary>
public sealed class RenderPipelineAssetInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;

    public RenderPipelineAssetInspectorViewModel(RenderPipelineAssetDocument document, UndoStack undo, AssetReferenceCatalog? catalog = null)
    {
        Document = document;
        _undo = undo;
        Sections =
        [
            new("Rendering",
            [
                new RenderPipelineAssetChoiceRow("Rendering Path", this, RenderPipelineAssetOptions.RenderingPaths,
                    v => v.RenderingPath, (v, i) => v with { RenderingPath = i }),
                new RenderPipelineAssetBoolRow("Depth Priming", this, v => v.DepthPriming, (v, b) => v with { DepthPriming = b }),
            ]),
            new("Quality",
            [
                new RenderPipelineAssetBoolRow("HDR", this, v => v.Hdr, (v, b) => v with { Hdr = b }),
                new RenderPipelineAssetChoiceRow("HDR Output", this, RenderPipelineAssetOptions.HdrOutputs,
                    v => v.HdrOutput, (v, i) => v with { HdrOutput = i }),
                new RenderPipelineAssetFloatRow("Render Scale", this, 0.1f, 2.0f, v => v.RenderScale, (v, f) => v with { RenderScale = f }),
                new RenderPipelineAssetUpscalerPriorityRow("Upscaler Priority", this),
            ]),
            new("Shadows",
            [
                new RenderPipelineAssetFloatRow("Max Distance", this, 0.0f, 100000.0f,
                    v => v.ShadowMaxDistance, (v, f) => v with { ShadowMaxDistance = f }),
                new RenderPipelineAssetChoiceRow("Cascade Count", this, ["1", "2", "3", "4"],
                    v => v.ShadowCascadeCount - 1, (v, i) => v with { ShadowCascadeCount = i + 1 }),
                new RenderPipelineAssetChoiceRow("Resolution", this, [.. RenderPipelineAssetOptions.ShadowResolutions.Select(r => r.ToString())],
                    v => RenderPipelineAssetOptions.ShadowResolutions.ToList().IndexOf(v.ShadowResolution),
                    (v, i) => v with { ShadowResolution = RenderPipelineAssetOptions.ShadowResolutions[i] }),
            ]),
            new("Post-processing",
            [
                new RenderPipelineAssetChoiceRow("Grading Mode", this, RenderPipelineAssetOptions.GradingModes,
                    v => v.GradingMode, (v, i) => v with { GradingMode = i }),
                new RenderPipelineAssetChoiceRow("LUT Size", this, ["16", "32", "64"],
                    v => v.LutSize switch { 16 => 0, 32 => 1, 64 => 2, _ => -1 },
                    (v, i) => v with { LutSize = new[] { 16, 32, 64 }[i] }),
            ]),
            new("Volumes", [new RenderPipelineAssetReferenceRow("Default Volume Profile", this, catalog)]),
            new("Toon",
            [
                new RenderPipelineAssetBoolRow("Toon: Receive SSAO", this, v => v.ToonReceiveSsao, (v, b) => v with { ToonReceiveSsao = b }),
                new RenderPipelineAssetBoolRow("Toon: Receive SSR", this, v => v.ToonReceiveSsr, (v, b) => v with { ToonReceiveSsr = b }),
            ]),
            new("Renderer Features", [new RenderPipelineAssetFeaturesRow("Renderer Features", this)]),
        ];
        Document.Changed += OnDocumentChanged;
        Document.DirtyChanged += OnDocumentChanged;
    }

    public RenderPipelineAssetDocument Document { get; }

    public IReadOnlyList<RenderPipelineAssetSection> Sections { get; }

    /// <summary>見出しの文字（ファイル名。未保存のとき *）。</summary>
    public string Title => Document.DisplayName;

    public IEnumerable<RenderPipelineAssetRow> Rows => Sections.SelectMany(section => section.Rows);

    internal void Change(string name, Func<RenderPipelineAssetValues, RenderPipelineAssetValues> change)
    {
        _undo.Execute(RenderPipelineAssetCommands.Set(Document, $"Change {name}", change));
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        foreach (var row in Rows)
        {
            row.Refresh();
        }
        OnPropertyChanged(nameof(Title));
    }

    public void Dispose()
    {
        Document.Changed -= OnDocumentChanged;
        Document.DirtyChanged -= OnDocumentChanged;
    }
}
