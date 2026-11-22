using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector の 1 行。表示するか、使えるか、参照の種類、Volume の override までを持つ。
/// WPF の部品と画面は FR-INS-03 で作る。
/// </summary>
public sealed class FieldViewModel : ObservableObject
{
    private readonly ComponentInspectorViewModel _owner;
    private readonly ComponentData _data;
    private bool _isVisible = true;
    private bool _isEnabled = true;

    internal FieldViewModel(ComponentInspectorViewModel owner, FieldSchema schema, ComponentData data)
    {
        _owner = owner;
        _data = data;
        Schema = schema;
        // Volume のフィールドは {"override", "value"}（D-VOL-07）。型情報の既定値の形で見分ける。
        HasOverride = IsOverrideShape(schema.DefaultValue) || IsOverrideShape(data.Get(schema.Name));
    }

    public FieldSchema Schema { get; }

    public string Name => Schema.Name;

    /// <summary>ref のフィールドの参照の種類。ref でなければ null。</summary>
    public ReferenceSchema? Reference => Schema.Reference;

    /// <summary>Volume のフィールドは、override のチェックと値の 2 つを 1 行に持つ。</summary>
    public bool HasOverride { get; }

    public bool IsOverridden => HasOverride && Stored()?["override"]?.GetValue<bool>() == true;

    /// <summary>今の値。Volume のフィールドは、{"override", "value"} の value を返す。</summary>
    public JsonNode? Value => HasOverride ? Stored()?["value"] : Raw();

    public bool IsVisible
    {
        get => _isVisible;
        private set => SetProperty(ref _isVisible, value);
    }

    public bool IsEnabled
    {
        get => _isEnabled;
        private set => SetProperty(ref _isEnabled, value);
    }

    /// <summary>Volume のフィールドでは value だけを書き換え、override は変えない。</summary>
    public void SetValue(JsonNode? value)
    {
        var copy = value?.DeepClone();
        if (HasOverride)
        {
            EnsureStored()["value"] = copy;
        }
        else
        {
            _data.Set(Name, copy);
        }
        OnPropertyChanged(nameof(Value));
        // 条件は同じコンポーネントのほかの行の値を見るので、全行を計算し直す。
        _owner.Refresh();
    }

    /// <exception cref="InvalidOperationException">Volume のフィールドでないとき。</exception>
    public void SetOverride(bool isOverridden)
    {
        if (!HasOverride)
        {
            throw new InvalidOperationException($"override を持たないフィールド: {Name}");
        }
        EnsureStored()["override"] = JsonValue.Create(isOverridden);
        OnPropertyChanged(nameof(IsOverridden));
    }

    internal void Refresh(Func<string, JsonNode?> getValue)
    {
        IsVisible = Schema.VisibleIf?.Evaluate(getValue) ?? true;
        IsEnabled = Schema.EnabledIf?.Evaluate(getValue) ?? true;
    }

    private static bool IsOverrideShape(JsonNode? node)
    {
        return node is JsonObject { Count: 2 } json
            && json["override"] is JsonValue flag && flag.TryGetValue<bool>(out _)
            && json.ContainsKey("value");
    }

    private JsonNode? Raw()
    {
        // データに無いフィールド（型情報に足されたばかり）は、既定値として見せる。
        return _data.Values.TryGetValue(Name, out var stored) ? stored : Schema.DefaultValue;
    }

    private JsonObject? Stored()
    {
        return Raw() as JsonObject;
    }

    private JsonObject EnsureStored()
    {
        if (_data.Values.TryGetValue(Name, out var stored) && stored is JsonObject json)
        {
            return json;
        }
        var created = Schema.DefaultValue?.DeepClone().AsObject()
            ?? throw new InvalidOperationException($"override の形の既定値が無い: {Name}");
        _data.Set(Name, created);
        return created;
    }
}

public sealed class ComponentInspectorViewModel
{
    private readonly ComponentData _data;
    private readonly Dictionary<string, FieldViewModel> _fieldsByName = [];

    internal ComponentInspectorViewModel(ComponentSchema schema, ComponentData data)
    {
        _data = data;
        TypeName = schema.TypeName;
        var fields = new List<FieldViewModel>();
        foreach (var field in schema.Fields)
        {
            var row = new FieldViewModel(this, field, data);
            fields.Add(row);
            _fieldsByName[field.Name] = row;
        }
        Fields = fields;
        Refresh();
    }

    public string TypeName { get; }

    public IReadOnlyList<FieldViewModel> Fields { get; }

    /// <exception cref="KeyNotFoundException">型情報に無いフィールド名のとき。</exception>
    public FieldViewModel Field(string name)
    {
        return _fieldsByName.TryGetValue(name, out var row)
            ? row
            : throw new KeyNotFoundException($"{TypeName} に無いフィールド: {name}");
    }

    internal void Refresh()
    {
        foreach (var row in Fields)
        {
            row.Refresh(GetConditionValue);
        }
    }

    // 条件が比べるのは値そのもの。Volume のフィールドは、override ではなく value を比べる。
    private JsonNode? GetConditionValue(string name)
    {
        return _fieldsByName.TryGetValue(name, out var row) ? row.Value : _data.Get(name);
    }
}

public static class InspectorViewModelBuilder
{
    /// <summary>型情報とコンポーネントの値から、フィールドの行の ViewModel を作る。</summary>
    /// <exception cref="KeyNotFoundException">型情報に無いコンポーネントのとき。</exception>
    public static ComponentInspectorViewModel Build(SchemaDocument schema, ComponentData data)
    {
        var component = schema.FindComponent(data.TypeName)
            ?? throw new KeyNotFoundException($"型情報に無いコンポーネント: {data.TypeName}");
        return Build(component, data);
    }

    public static ComponentInspectorViewModel Build(ComponentSchema component, ComponentData data)
    {
        return new ComponentInspectorViewModel(component, data);
    }
}
