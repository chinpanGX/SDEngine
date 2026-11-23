using System.ComponentModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>
/// Rendering Debugger のパネル 1 つ（タブ）。定義（<c>DebugGetPanels</c>）から作り、ウィジェットを定義の順に持つ。
/// 値を変えたら <c>setWidget</c>（パネル名、widget_id、値）、ボタンを押したら <c>invoke</c> を呼ぶ（送るのは <see cref="RenderingDebuggerViewModel"/>）。
/// ランタイムの値を反映しているあいだ（<see cref="ApplyValues"/>）の変更は、送り返さない。
/// </summary>
public sealed class DebugPanelViewModel : ObservableObject, IDisposable
{
    private readonly DebugWidgetViewModelFactory.Result _widgets;
    private readonly Action<string, string, JsonNode?> _setWidget;
    private bool _applying;

    internal DebugPanelViewModel(
        JsonObject definition, Action<string, string, JsonNode?> setWidget, Action<string, string> invoke, Action<bool>? setRenderGraphLive = null)
    {
        Name = definition["name"] is JsonValue value && value.TryGetValue<string>(out var name) && name.Length > 0
            ? name
            : throw new InvalidDataException("パネルの定義に name が無い");
        _setWidget = setWidget;
        _widgets = DebugWidgetViewModelFactory.Create(definition, widgetId => invoke(Name, widgetId), setRenderGraphLive);
        foreach (var row in _widgets.Widgets.OfType<FieldRowViewModel>())
        {
            row.PropertyChanged += OnRowPropertyChanged;
        }
    }

    /// <summary>タブの名前。パネルの ID でもある（<c>DebugSubscribe</c> の panels、<c>DebugValues</c> のキー）。</summary>
    public string Name { get; }

    /// <summary>ウィジェットの ViewModel（定義の順）。値のウィジェットは Inspector と同じ <see cref="FieldRowViewModel"/> の派生。</summary>
    public IReadOnlyList<object> Widgets => _widgets.Widgets;

    /// <summary>ランタイムが送った Render Graph の情報（<c>RenderGraphSnapshot</c>）を、このパネルの Render Graph Viewer に当てる。</summary>
    internal void ApplyRenderGraphSnapshot(RenderGraphSnapshotModel snapshot)
    {
        foreach (var viewer in _widgets.Widgets.OfType<RenderGraphViewerViewModel>())
        {
            viewer.Apply(snapshot);
        }
    }

    /// <summary><c>DebugValues</c> の、このパネルの分（ウィジェットの名前から値へのオブジェクト）を反映する。無いウィジェットは前の値のまま。</summary>
    internal void ApplyValues(JsonObject values)
    {
        _applying = true;
        try
        {
            foreach (var (widgetId, value) in values)
            {
                var field = _widgets.Inspector?.Fields.FirstOrDefault(candidate => candidate.Name == widgetId);
                if (field is not null)
                {
                    field.SetValue(value);
                    continue;
                }
                _widgets.Targets.FirstOrDefault(target => target.Name == widgetId)?.ApplyValue(value);
            }
        }
        finally
        {
            _applying = false;
        }
    }

    public void Dispose()
    {
        foreach (var row in _widgets.Widgets.OfType<FieldRowViewModel>())
        {
            row.PropertyChanged -= OnRowPropertyChanged;
        }
        _widgets.Dispose();
    }

    private void OnRowPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (_applying || e.PropertyName != "Value" || sender is not FieldRowViewModel row)
        {
            return;
        }
        _setWidget(Name, row.Name, row.Field.Value?.DeepClone());
    }
}
