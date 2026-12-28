using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// 構造体の中の値を、部品の項目と同じ欄で編集できるようにする。
/// 構造体の値の写しの上に <see cref="ComponentInspectorViewModel"/> を作り、確定とドラッグを、親の項目の全体を書くコマンドに変える。
/// 中の道（<c>startLifetime.scalar</c>）で書かないのは、Prefab の上書きが、項目の全体の変更だけを記録するため。
/// </summary>
internal sealed class StructFieldInspector : IFieldEditSink, IDisposable
{
    private readonly FieldViewModel _parent;
    private readonly StructSchema _schema;
    private readonly Func<JsonNode?, JsonObject?> _find;
    private readonly Func<bool> _isAllowed;
    private readonly ComponentData _mirror;

    /// <summary>項目そのものが構造体のとき。</summary>
    public StructFieldInspector(FieldViewModel parent)
        : this(parent, parent.Schema, parent.Name, value => value as JsonObject, () => true)
    {
    }

    /// <summary>構造体の並びの、要素 1 つ。</summary>
    /// <param name="isAllowed">親の項目の条件のほかに、並びを編集できるか。</param>
    public StructFieldInspector(FieldViewModel list, int index, Func<bool> isAllowed)
        : this(
            list, list.Schema.Element!, $"{list.Name}.{index}",
            value => value is JsonArray array && index < array.Count ? array[index] as JsonObject : null, isAllowed)
    {
    }

    private StructFieldInspector(
        FieldViewModel parent, FieldSchema field, string path, Func<JsonNode?, JsonObject?> find, Func<bool> isAllowed)
    {
        _parent = parent;
        _find = find;
        _isAllowed = isAllowed;
        var document = parent.Owner.Document;
        _schema = document?.FindStruct(field.StructName ?? string.Empty)
            ?? throw new InvalidOperationException($"型情報に無い構造体: {field.StructName}（{parent.Name}）");
        var typeName = $"{parent.Owner.TypeName}.{path}";
        _mirror = new ComponentData(typeName);
        FillMirror();
        Inspector = new ComponentInspectorViewModel(
            new ComponentSchema(typeName, _schema), _mirror, null, document, allowCustomEditor: false, sink: this);
        parent.PropertyChanged += OnParentChanged;
    }

    /// <summary>構造体の中の値の、項目の一覧。</summary>
    public ComponentInspectorViewModel Inspector { get; }

    public UndoStack Undo => _parent.Owner.Undo ?? throw new InvalidOperationException("履歴につないでいない項目は編集できない");

    public bool CanEdit => _parent.IsEnabled && _parent.Owner.CanEdit(_parent) && _isAllowed() && _find(_parent.Value) is not null;

    public IUndoableCommand CreateSetValue(FieldViewModel field, JsonNode? value)
    {
        var whole = _parent.Value!.DeepClone();
        _find(whole)![field.Name] = value?.DeepClone();
        return _parent.Owner.CreateSetCommand(_parent, whole);
    }

    /// <summary>項目に合う欄を作る。</summary>
    public static FieldRowViewModel CreateRow(FieldViewModel field)
    {
        return field.Schema switch
        {
            { FieldType: "curve" } => new CurveEditorViewModel(field),
            { FieldType: "gradient" } => new GradientEditorViewModel(field),
            { FieldType: "struct", StructName: "MinMaxCurve" } => new MinMaxCurveRowViewModel(field),
            { FieldType: "struct", StructName: "MinMaxGradient" } => new MinMaxGradientRowViewModel(field),
            _ => FieldRowFactory.Create(field),
        };
    }

    public void Dispose()
    {
        _parent.PropertyChanged -= OnParentChanged;
        Inspector.Dispose();
    }

    private void FillMirror()
    {
        if (_find(_parent.Value) is not { } value)
        {
            // 並びから消えた要素。持ち主が、この後で捨てる。
            return;
        }
        foreach (var field in _schema.Fields)
        {
            _mirror.Set(field.Name, (value.TryGetPropertyValue(field.Name, out var node) ? node : field.DefaultValue)?.DeepClone());
        }
    }

    private void OnParentChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(FieldViewModel.Value))
        {
            FillMirror();
        }
        if (e.PropertyName is nameof(FieldViewModel.Value) or nameof(FieldViewModel.IsEnabled))
        {
            // 値だけでなく、編集できるか（CanEdit）も親で変わる。
            Inspector.NotifyDataReplaced();
        }
    }
}
