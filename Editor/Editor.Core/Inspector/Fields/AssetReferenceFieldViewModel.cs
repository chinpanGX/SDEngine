using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// アセット参照の欄（<c>ftype</c> が <c>ref</c>、<c>{"kind":"asset","assetType":…}</c>。FR-INS-07）。アセット名か None を出す。
/// <see cref="AssetType"/> に合うアセットのドロップ（<see cref="Drop"/>）と、選択リスト（<see cref="CreatePicker"/>）のどちらでも割り当てられる。
/// 値は <c>{"guid", "fileID"}</c>（D-CNV-09）で、None は null。割り当ては Undo 1 回（<c>SetFieldsCommand</c>）。
/// 並び（<see cref="AssetReferenceListFieldViewModel"/>）の要素の欄にも、同じクラスを使う（ラベルは「Element N」）。
/// </summary>
public sealed class AssetReferenceFieldViewModel : FieldRowViewModel
{
    private readonly AssetReferenceListFieldViewModel? _list;
    private readonly int _index;

    public AssetReferenceFieldViewModel(FieldViewModel field) : this(field, null, -1)
    {
    }

    /// <summary>並びの <paramref name="index"/> 番目の要素の欄。<paramref name="field"/> は並びのフィールド。</summary>
    internal AssetReferenceFieldViewModel(FieldViewModel field, AssetReferenceListFieldViewModel? list, int index) : base(field)
    {
        _list = list;
        _index = index;
        var schema = list is null ? field.Schema.Reference : field.Schema.Element?.Reference;
        Schema = schema ?? throw new ArgumentException($"アセット参照でないフィールド: {field.Name}", nameof(field));
        // 並びの要素は、並び（AssetReferenceListFieldViewModel）が値の変更を知らせる。要素は作り直されるので、ここでは購読しない。
        if (list is null)
        {
            field.PropertyChanged += OnFieldChanged;
        }
    }

    /// <summary>型情報の参照（<c>kind</c>、<c>assetType</c>）。</summary>
    public ReferenceSchema Schema { get; }

    /// <summary>欄が受ける種類（<c>assetType</c>。Material、Mesh など）。</summary>
    public string AssetType => Schema.AssetType;

    public override string Label => _list is null ? base.Label : $"Element {_index}";

    /// <summary>UI 自動化の ID。並びの要素は <c>Inspector.MeshRenderer.materials.Element0</c>。</summary>
    public override string AutomationId => _list is null ? base.AutomationId : $"{base.AutomationId}.Element{_index}";

    /// <summary>今の参照（<c>{"guid", "fileID"}</c>）。None は null。</summary>
    public JsonNode? Reference => _list is null ? Field.Value : _list.GetElement(_index);

    /// <summary>割り当てが無い（null か、前の形の空のパス）。</summary>
    public bool IsNone => Reference is not { } reference || (reference is JsonValue text && text.TryGetValue<string>(out var path) && path.Length == 0);

    /// <summary>
    /// 欄の文字。アセットの名前（サブアセットは <c>.meta</c> の名前）、割り当てが無ければ「None (種類)」、参照先が見つからなければ「Missing (種類)」。
    /// プロジェクトにつないでいない（名前を引けない）ときは、GUID を出す。
    /// </summary>
    public string DisplayText
    {
        get
        {
            var reference = Reference;
            if (reference is null || IsNone)
            {
                return $"None ({AssetType})";
            }
            // 前の形（パスの文字列。Volume の Profile の Texture。D-VOL-11）は、GUID に直せなかったもの（Runtime は無参照として読む）。
            // 保存のために値は残し、欄には「見つからない」を出す。元のパスは ToolTipText に出す。
            if (reference is JsonValue legacy && legacy.TryGetValue<string>(out _))
            {
                return $"Missing ({AssetType})";
            }
            if (Field.Owner.Assets is not { } catalog)
            {
                return reference["guid"]?.ToString() ?? $"Missing ({AssetType})";
            }
            return catalog.FindName(reference) ?? $"Missing ({AssetType})";
        }
    }

    /// <summary>欄のツールチップ。GUID に直せなかった前の形のパスがあれば、そのパス。無ければ null。</summary>
    public string? ToolTipText => Reference is JsonValue legacy && legacy.TryGetValue<string>(out var path) && path.Length > 0 ? path : null;

    /// <summary>ドロップで受けられるか（欄が編集できて、種類が合うとき）。</summary>
    public bool CanAccept(AssetDragData? data)
    {
        return data is not null && IsEnabled && data.Accepts(AssetType);
    }

    /// <summary>ドロップ。受けられれば割り当てて true、受けられなければ何もせず false。</summary>
    public bool Drop(AssetDragData? data)
    {
        if (!CanAccept(data))
        {
            return false;
        }
        Assign(data);
        return true;
    }

    /// <summary>割り当てる（None は null）。Undo 1 回。種類が合うかは見ない（選択リストは合うものだけを出す）。</summary>
    public void Assign(AssetDragData? data)
    {
        Write(data?.ToReference());
    }

    /// <summary>選択リスト。割り当ては <see cref="Assign"/>。</summary>
    public AssetPickerViewModel CreatePicker()
    {
        return AssetPickerViewModel.ForAssets(AssetType, Field.Owner.Assets, Assign);
    }

    /// <summary>
    /// 参照先の Material（<c>.mat</c>）のパス。Material 以外、None、組み込み、見つからないときは null。
    /// </summary>
    public string? MaterialPath
    {
        get
        {
            var path = Field.Owner.Assets?.FindPath(Reference);
            return path is not null && path.EndsWith(".mat", StringComparison.OrdinalIgnoreCase) ? path : null;
        }
    }

    /// <summary>参照先の Material を Inspector で開けるか。</summary>
    public bool CanOpen => (Field.Owner.OpenAsset is not null && MaterialPath is not null)
        || (Field.Owner.OpenVrmMaterial is not null && Field.Owner.Assets?.FindVrmMaterial(Reference) is not null);

    /// <summary>
    /// 参照先の Material を Inspector で開く（Project で選んだときと同じ Material の Inspector が出る。S-09。FR-INS-08）。
    /// 開けないとき（<see cref="CanOpen"/> が false）は何もしない。
    /// </summary>
    public void Open()
    {
        if (Field.Owner.OpenAsset is { } open && MaterialPath is { } path)
        {
            open(path);
        }
        else if (Field.Owner.OpenVrmMaterial is { } openVrm && Field.Owner.Assets?.FindVrmMaterial(Reference) is var (vrmPath, index))
        {
            openVrm(vrmPath, index);
        }
    }

    internal void NotifyValueChanged()
    {
        OnPropertyChanged(nameof(CanOpen));
        OnPropertyChanged(nameof(Reference));
        OnPropertyChanged(nameof(IsNone));
        OnPropertyChanged(nameof(DisplayText));
        OnPropertyChanged(nameof(ToolTipText));
    }

    private void Write(JsonNode? value)
    {
        if (_list is null)
        {
            CommitValue(value);
        }
        else
        {
            _list.SetElement(_index, value);
        }
    }

    private protected override void OnDetach()
    {
        Field.PropertyChanged -= OnFieldChanged;
    }

    private void OnFieldChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            NotifyValueChanged();
        }
    }
}
