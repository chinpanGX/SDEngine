using System.Collections.ObjectModel;
using System.Globalization;
using System.Text.Json.Nodes;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>
/// ウィジェットの値を、ランタイムの <c>DebugValues</c> から受け取る ViewModel。
/// enum、bool、int、float は Inspector と同じ部品（<c>FieldRowViewModel</c> の派生）を使うので、これは実装しない。
/// </summary>
internal interface IDebugValueTarget
{
    /// <summary>ウィジェットの名前（パネルの中の widget_id）。</summary>
    string Name { get; }

    /// <summary>ランタイムが送った値を反映する。形が合わない値は無視する。</summary>
    void ApplyValue(JsonNode? value);
}

/// <summary>ボタン（<c>widget: "button"</c>）。押したら <c>DebugInvoke</c> を送る。</summary>
public sealed class ButtonWidgetViewModel
{
    public ButtonWidgetViewModel(string name, string tooltip, Action invoke)
    {
        Name = name;
        Label = Inspector.DisplayNames.Nicify(name);
        Tooltip = tooltip;
        InvokeCommand = new RelayCommand(invoke);
    }

    public string Name { get; }

    public string Label { get; }

    public string Tooltip { get; }

    public ICommand InvokeCommand { get; }
}

/// <summary>読み取り専用の値（<c>widget: "readonly"</c>）。値は文字にして出す。</summary>
public sealed partial class ReadOnlyValueWidgetViewModel : ObservableObject, IDebugValueTarget
{
    [ObservableProperty]
    private string _text = "";

    [ObservableProperty]
    private JsonNode? _value;

    public ReadOnlyValueWidgetViewModel(string name, string fieldType, string unit)
    {
        Name = name;
        Label = Inspector.DisplayNames.Nicify(name);
        FieldType = fieldType;
        Unit = unit;
    }

    public string Name { get; }

    public string Label { get; }

    /// <summary>型情報の ftype（float、int、bool、string など）。</summary>
    public string FieldType { get; }

    public string Unit { get; }

    public void ApplyValue(JsonNode? value)
    {
        Value = value?.DeepClone();
        Text = Format(value, Unit);
    }

    internal static string Format(JsonNode? value, string unit)
    {
        var text = value switch
        {
            null => "",
            JsonValue json when json.TryGetValue<string>(out var s) => s,
            JsonValue json when json.TryGetValue<bool>(out var b) => b ? "True" : "False",
            JsonValue json when json.TryGetValue<long>(out var l) => l.ToString(CultureInfo.InvariantCulture),
            JsonValue json when json.TryGetValue<double>(out var d) => d.ToString("0.###", CultureInfo.InvariantCulture),
            _ => value.ToJsonString(),
        };
        return unit.Length > 0 && text.Length > 0 ? $"{text} {unit}" : text;
    }
}

/// <summary>表の列。</summary>
public sealed record DebugTableColumn(string Name, string FieldType);

/// <summary>
/// 表（<c>widget: "table"</c>）。値は行の配列で、1 行は列の順の配列（または列の名前から値へのオブジェクト）。
/// セルは文字にして持つ。
/// </summary>
public sealed class TableWidgetViewModel : IDebugValueTarget
{
    public TableWidgetViewModel(string name, IReadOnlyList<DebugTableColumn> columns)
    {
        Name = name;
        Label = Inspector.DisplayNames.Nicify(name);
        Columns = columns;
    }

    public string Name { get; }

    public string Label { get; }

    public IReadOnlyList<DebugTableColumn> Columns { get; }

    /// <summary>行。1 行は、列の順の文字。</summary>
    public ObservableCollection<IReadOnlyList<string>> Rows { get; } = [];

    public void ApplyValue(JsonNode? value)
    {
        if (value is not JsonArray rows)
        {
            return;
        }
        Rows.Clear();
        foreach (var row in rows)
        {
            Rows.Add(Columns.Select((column, index) => ReadOnlyValueWidgetViewModel.Format(CellOf(row, column, index), "")).ToList());
        }
    }

    private static JsonNode? CellOf(JsonNode? row, DebugTableColumn column, int index)
    {
        return row switch
        {
            JsonArray array => index < array.Count ? array[index] : null,
            JsonObject json => json[column.Name],
            _ => null,
        };
    }
}

/// <summary>折れ線グラフ（<c>widget: "lineGraph"</c>）。点は古いものから順に並び、<see cref="Length"/> を超えた古い点は捨てる。</summary>
public sealed partial class LineGraphWidgetViewModel : ObservableObject, IDebugValueTarget
{
    [ObservableProperty]
    private IReadOnlyList<float> _points = [];

    public LineGraphWidgetViewModel(string name, int length)
    {
        Name = name;
        Label = Inspector.DisplayNames.Nicify(name);
        Length = length;
    }

    public string Name { get; }

    public string Label { get; }

    /// <summary>点の数の上限（履歴の長さ）。</summary>
    public int Length { get; }

    public void ApplyValue(JsonNode? value)
    {
        if (value is not JsonArray array)
        {
            return;
        }
        var points = array
            .Select(point => point is JsonValue json && json.TryGetValue<double>(out var number) ? (float)number : 0f)
            .ToList();
        if (points.Count > Length)
        {
            points.RemoveRange(0, points.Count - Length);
        }
        Points = points;
    }
}
