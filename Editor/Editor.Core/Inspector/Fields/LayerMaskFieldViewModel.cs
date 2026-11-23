using System.ComponentModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// LayerMask のフィールド（Camera の Volume Mask）。選び方は Unity と同じドロップダウン: Nothing、Everything と、
/// Layer ごとのチェック（25_Inspector 3.4 節）。Layer の一覧は固定の既定値（<see cref="TagLayerDefaults.NamedLayers"/>）。
/// 値は 32 ビットの集合（ビット i が Layer i）で、JSON では整数 1 つ。
/// </summary>
[PropertyDrawer("layerMask")]
public sealed class LayerMaskFieldViewModel : FieldRowViewModel
{
    /// <summary>全 Layer を選んだ値。</summary>
    public const uint EverythingBits = 0xFFFFFFFFu;

    public LayerMaskFieldViewModel(FieldViewModel field) : base(field)
    {
        Layers = [.. TagLayerDefaults.NamedLayers.Select(layer => new LayerMaskItemViewModel(this, layer))];
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>名前のある Layer ごとのチェック（固定の一覧の順）。</summary>
    public IReadOnlyList<LayerMaskItemViewModel> Layers { get; }

    /// <summary>今の値（ビットの集合）。数でなければ、全 Layer。</summary>
    public uint Bits
    {
        get
        {
            return SchemaValueCheck.TryGetNumber(Field.Value, out var number) && number >= 0 && number <= EverythingBits
                ? (uint)number
                : EverythingBits;
        }
    }

    public bool IsEverything => Bits == EverythingBits;

    public bool IsNothing => Bits == 0;

    /// <summary>
    /// 閉じているときの表示。全部は「Everything」、なしは「Nothing」、名前のある Layer だけなら名前を「, 」でつなぐ。
    /// 名前のない Layer を含み、全部でなければ「Mixed ...」。
    /// </summary>
    public string Summary
    {
        get
        {
            var bits = Bits;
            if (bits == EverythingBits)
            {
                return "Everything";
            }
            if (bits == 0)
            {
                return "Nothing";
            }
            var namedMask = TagLayerDefaults.NamedLayers.Aggregate(0u, (mask, layer) => mask | (1u << layer.Index));
            if ((bits & ~namedMask) != 0)
            {
                return "Mixed ...";
            }
            return string.Join(", ", TagLayerDefaults.NamedLayers.Where(layer => (bits & (1u << layer.Index)) != 0).Select(layer => layer.Name));
        }
    }

    public void SelectNothing()
    {
        Commit(0);
    }

    public void SelectEverything()
    {
        Commit(EverythingBits);
    }

    /// <summary>値を確定する（Undo 1 回）。今の値と同じなら何もしない。</summary>
    public void Commit(uint bits)
    {
        CommitValue(JsonValue.Create((long)bits));
    }

    internal bool IsLayerChecked(int index)
    {
        return (Bits & (1u << index)) != 0;
    }

    internal void SetLayerChecked(int index, bool isChecked)
    {
        Commit(isChecked ? Bits | (1u << index) : Bits & ~(1u << index));
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            OnPropertyChanged(nameof(Bits));
            OnPropertyChanged(nameof(IsEverything));
            OnPropertyChanged(nameof(IsNothing));
            OnPropertyChanged(nameof(Summary));
            foreach (var layer in Layers)
            {
                layer.NotifyChanged();
            }
        }
    }
}

/// <summary>LayerMask の、Layer 1 つのチェック。</summary>
public sealed class LayerMaskItemViewModel : ObservableObject
{
    private readonly LayerMaskFieldViewModel _owner;

    internal LayerMaskItemViewModel(LayerMaskFieldViewModel owner, LayerOption layer)
    {
        _owner = owner;
        Index = layer.Index;
        Name = layer.Name;
        AutomationId = $"{owner.AutomationId}.{layer.Name}";
    }

    public int Index { get; }

    public string Name { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.Camera.volumeMask.Default</c> など）。</summary>
    public string AutomationId { get; }

    /// <summary>チェックの切り替えは、値の確定 1 回（Undo 1 回）。</summary>
    public bool IsChecked
    {
        get => _owner.IsLayerChecked(Index);
        set => _owner.SetLayerChecked(Index, value);
    }

    internal void NotifyChanged()
    {
        OnPropertyChanged(nameof(IsChecked));
    }
}
