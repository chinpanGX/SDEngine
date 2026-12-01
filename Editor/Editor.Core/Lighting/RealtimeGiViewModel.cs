using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Debugger;

namespace SDEngine.Editor.Core.Lighting;

/// <summary>
/// Lighting ウィンドウの Realtime GI の節（FR-LGT-02）。値は Rendering Debugger の GI パネルのウィジェットから読み、
/// 同じ書き方で出す（GI パネルと食い違わないように）。新しいメッセージは作らない（D-EDT-16）。デバッグ表示は置かない（D-GI-09）。
/// 節が開いているあいだ（<see cref="IsActive"/>）だけ、GI パネルを購読する（D-DOC-122）。
/// </summary>
public sealed partial class RealtimeGiViewModel : ObservableObject, IDisposable
{
    /// <summary>GI パネルの名前（ランタイムの SurfaceCacheDebugPanel）。</summary>
    public const string GiPanelName = "GI";

    /// <summary>Renderer Feature の名前（ランタイムの <c>SurfaceCacheGIFeature::NAME</c>）。</summary>
    public const string FeatureName = "Surface Cache GI";

    private readonly RenderingDebuggerViewModel _debugger;
    private readonly RenderPipelineAssetDocument? _pipeline;
    private readonly Action? _openRenderingDebugger;
    private IDisposable? _subscription;

    [ObservableProperty]
    private string _rendererFeatureText = "";

    [ObservableProperty]
    private string _hashOccupancyText = "";

    [ObservableProperty]
    private string _patchesText = "";

    [ObservableProperty]
    private string _passTimesText = "";

    /// <param name="debugger">GI パネルの定義と値を持つ Rendering Debugger。購読と <c>DebugSetWidget</c> もここを通す。</param>
    /// <param name="pipeline">使っている Render Pipeline Asset。無ければ Renderer Feature は Not Added。</param>
    /// <param name="openRenderingDebugger">Rendering Debugger のパネルを開く処理（View の側が渡す）。</param>
    public RealtimeGiViewModel(RenderingDebuggerViewModel debugger, RenderPipelineAssetDocument? pipeline, Action? openRenderingDebugger = null)
    {
        _debugger = debugger;
        _pipeline = pipeline;
        _openRenderingDebugger = openRenderingDebugger;
        _debugger.ValuesApplied += OnValuesApplied;
        if (_pipeline is not null)
        {
            _pipeline.Changed += OnPipelineChanged;
        }
        UpdateRendererFeature();
    }

    /// <summary>節が開いていて、ウィンドウが見えているか。true のあいだだけ GI パネルを購読し、値を出す。</summary>
    public bool IsActive
    {
        get => _subscription is not null;
        set
        {
            if (value == IsActive)
            {
                return;
            }
            if (value)
            {
                _subscription = _debugger.AddSubscription(GiPanelName);
                UpdateValues();
            }
            else
            {
                _subscription!.Dispose();
                _subscription = null;
            }
            OnPropertyChanged();
        }
    }

    /// <summary>GI パネルの Reset Cache ボタンを、<c>DebugSetWidget</c> で押す（D-EDT-16）。</summary>
    [RelayCommand]
    private void ResetCache()
    {
        _debugger.SetWidgetValue(GiPanelName, "resetCache", JsonValue.Create(true));
    }

    /// <summary>Rendering Debugger を開いて、GI タブを選ぶ。</summary>
    [RelayCommand]
    private void OpenRenderingDebugger()
    {
        _openRenderingDebugger?.Invoke();
        _debugger.SelectPanel(GiPanelName);
    }

    public void Dispose()
    {
        IsActive = false;
        _debugger.ValuesApplied -= OnValuesApplied;
        if (_pipeline is not null)
        {
            _pipeline.Changed -= OnPipelineChanged;
        }
    }

    private void OnValuesApplied(object? sender, EventArgs e)
    {
        if (IsActive)
        {
            UpdateValues();
        }
    }

    private void OnPipelineChanged(object? sender, EventArgs e) => UpdateRendererFeature();

    private void UpdateRendererFeature()
    {
        // 並んでいなければ Not Added、有効の印が外れていれば Disabled、ほかは Enabled（D-EDT-41）。
        var feature = _pipeline?.Values.RendererFeatures.FirstOrDefault(f => f.Name == FeatureName);
        RendererFeatureText = feature is null ? "Not Added" : feature.Enabled ? "Enabled" : "Disabled";
    }

    private void UpdateValues()
    {
        if (_debugger.FindPanel(GiPanelName) is not { } panel)
        {
            return;
        }
        string Text(string name) =>
            panel.Widgets.OfType<ReadOnlyValueWidgetViewModel>().FirstOrDefault(widget => widget.Name == name)?.Text ?? "";
        var occupancy = panel.Widgets.OfType<LineGraphWidgetViewModel>().FirstOrDefault(widget => widget.Name == "hashOccupancy");
        HashOccupancyText = occupancy is { Points.Count: > 0 }
            ? (occupancy.Points[^1] * 100.0f).ToString("0", CultureInfo.InvariantCulture) + " %"
            : "";
        PatchesText = Text("patches");
        PassTimesText = $"Allocate {Text("allocateMs")}   Trace {Text("traceMs")}   Resolve {Text("resolveMs")}";
    }
}
