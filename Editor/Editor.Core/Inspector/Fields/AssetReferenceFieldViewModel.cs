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
        field.PropertyChanged += OnFieldChanged;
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

    public bool IsNone => Reference is null;

    /// <summary>
    /// 欄の文字。アセットの名前（サブアセットは <c>.meta</c> の名前）、割り当てが無ければ「None (種類)」、参照先が見つからなければ「Missing (種類)」。
    /// プロジェクトにつないでいない（名前を引けない）ときは、GUID を出す。
    /// </summary>
    public string DisplayText
    {
        get
        {
            var reference = Reference;
            if (reference is null)
            {
                return $"None ({AssetType})";
            }
            if (Field.Owner.Assets is not { } catalog)
            {
                return reference["guid"]?.ToString() ?? $"Missing ({AssetType})";
            }
            return catalog.FindName(reference) ?? $"Missing ({AssetType})";
        }
    }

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

    internal void NotifyValueChanged()
    {
        OnPropertyChanged(nameof(Reference));
        OnPropertyChanged(nameof(IsNone));
        OnPropertyChanged(nameof(DisplayText));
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

    private void OnFieldChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            NotifyValueChanged();
        }
    }
}
