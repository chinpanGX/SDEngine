using System.Collections.ObjectModel;
using System.Text.Json;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>
/// Rendering Debugger パネルの ViewModel。ランタイムが自己登録したパネル（タブ）を、接続したあとに
/// <c>DebugGetPanels</c> で取り、<see cref="Panels"/> にする。定義が変わったら（<c>DebugPanelsChanged</c>、
/// <c>StaleRevision</c>）取り直す。見えているパネルを <c>DebugSubscribe</c> し、届いた <c>DebugValues</c> を当てる。
/// ウィジェットの変更は、定義の版（<see cref="Revision"/>）を付けた <c>DebugSetWidget</c> と <c>DebugInvoke</c> で返す。
/// ランタイムが止まっている間は <see cref="IsRuntimeAvailable"/> が false になり、最後の値を出したままパネルを無効にする。
/// パネルの ViewModel として登録され、既定の置き場所は下段のタブ（既定レイアウト）。
/// </summary>
[EditorPanel(PanelIds.RenderingDebugger, "Rendering Debugger")]
public sealed partial class RenderingDebuggerViewModel : ObservableObject
{
    private readonly IRuntimeChannel? _channel;
    // ランタイムの GAME_VIEW_ID（Messages.h）。オーバーレイは Game View にだけ出す。
    private const int GameViewId = 1;
    private bool _isVisible = true;
    private bool _isOverlayVisible;
    private bool _rebuilding;
    private RenderGraphSnapshotModel? _latestRenderGraph;
    private readonly Dictionary<string, int> _extraSubscriptions = [];
    // 受け取った定義（パネルの名前ごと）。購読ごとのインスタンスを作るのに使う。
    private readonly Dictionary<string, JsonObject> _definitions = [];
    // 購読ごとのインスタンス（"<パネル名>@<購読の ID>"）。タブには出さず、選択（Camera、Component など）をタブと別に持つ。
    private readonly Dictionary<string, DebugPanelViewModel> _instances = [];

    [ObservableProperty]
    private DebugPanelViewModel? _selectedPanel;

    [ObservableProperty]
    private int _revision;

    [ObservableProperty]
    private bool _isRuntimeAvailable;

    /// <summary>つながっていない状態で作る（パネルの登録が、引数なしで作れるようにするため）。何も送らない。</summary>
    public RenderingDebuggerViewModel()
    {
        Toolbar = new RenderingDebuggerToolbarViewModel();
    }

    public RenderingDebuggerViewModel(IRuntimeChannel channel)
    {
        _channel = channel;
        Toolbar = new RenderingDebuggerToolbarViewModel(channel);
        IsRuntimeAvailable = channel.IsConnected;
        channel.Disconnected += () => IsRuntimeAvailable = false;
        channel.Connected += () => IsRuntimeAvailable = true;
    }

    /// <summary>パネルの上の行。今は Capture (PIX) のボタンだけ。</summary>
    public RenderingDebuggerToolbarViewModel Toolbar { get; }

    /// <summary>パネルの一覧（タブ。名前の順）。</summary>
    public ObservableCollection<DebugPanelViewModel> Panels { get; } = [];

    /// <summary>
    /// パネルが画面に見えているか。見えていなければ、何も購読しない（ランタイムは値を送らない）。
    /// 画面が開いたとき true、閉じたとき false にする。初めは true。
    /// </summary>
    public bool IsVisible
    {
        get => _isVisible;
        set
        {
            if (SetProperty(ref _isVisible, value))
            {
                Subscribe();
            }
        }
    }

    /// <summary>届いた <c>DebugValues</c> を、パネルに当て終えたとき（パネルの外で同じ値を出す画面が、読み直すため）。</summary>
    public event EventHandler? ValuesApplied;

    /// <summary>
    /// パネルの外（Lighting ウィンドウなど）から、パネルの値を購読する。返した物を Dispose すると、やめる。
    /// <c>DebugSubscribe</c> は全置き換えなので、ここで数えて、見えているタブとの和を送る（片方がやめても、もう片方には届き続ける）。
    /// 名前を "<パネル名>@<購読の ID>" にすると、タブと別の選択を持つインスタンスを購読する（<see cref="FindPanel"/> で引ける）。
    /// </summary>
    public IDisposable AddSubscription(string panelName)
    {
        _extraSubscriptions[panelName] = _extraSubscriptions.GetValueOrDefault(panelName) + 1;
        CreateInstance(panelName);
        Subscribe();
        return new Subscription(this, panelName);
    }

    /// <summary>名前でパネル（タブか、購読ごとのインスタンス）を探す。定義を取り直すと作り直されるので、持ち続けずに毎回探す。</summary>
    public DebugPanelViewModel? FindPanel(string panelName) =>
        Panels.FirstOrDefault(panel => panel.Name == panelName) ?? _instances.GetValueOrDefault(panelName);

    /// <summary>名前でタブを選ぶ。無ければ何もしない。</summary>
    public void SelectPanel(string panelName)
    {
        if (FindPanel(panelName) is { } panel)
        {
            SelectedPanel = panel;
        }
    }

    private void RemoveSubscription(string panelName)
    {
        if (!_extraSubscriptions.TryGetValue(panelName, out var count))
        {
            return;
        }
        if (count <= 1)
        {
            _extraSubscriptions.Remove(panelName);
            if (_instances.Remove(panelName, out var instance))
            {
                instance.Dispose();
            }
        }
        else
        {
            _extraSubscriptions[panelName] = count - 1;
        }
        Subscribe();
    }

    private sealed class Subscription(RenderingDebuggerViewModel owner, string panelName) : IDisposable
    {
        private bool _disposed;

        public void Dispose()
        {
            if (!_disposed)
            {
                _disposed = true;
                owner.RemoveSubscription(panelName);
            }
        }
    }

    /// <summary>
    /// ゲーム画面（Game View）に Rendering Debugger を重ねるか。メニューから変えると <c>DebugSetOverlay</c>
    /// を送る。ランタイムの Ctrl+Backspace で変わったときは、<c>DebugOverlayChanged</c> で合わせる（送り返さない）。
    /// </summary>
    public bool IsOverlayVisible
    {
        get => _isOverlayVisible;
        set
        {
            if (SetProperty(ref _isOverlayVisible, value))
            {
                Send(Envelope.Create(EnvelopeKind.Command, DebugSetOverlay.MessageType,
                    new DebugSetOverlay { ViewId = GameViewId, Visible = value }));
            }
        }
    }

    private void OnOverlayChanged(DebugOverlayChanged message)
    {
        if (message.ViewId == GameViewId)
        {
            SetProperty(ref _isOverlayVisible, message.Visible, nameof(IsOverlayVisible));
        }
    }

    /// <summary>
    /// ランタイムからのイベントの受け手を足す。<c>RuntimeReady</c>（つながって初期化が済んだ）で定義を取る。
    /// すでにつながっているときは、すぐ取る。
    /// </summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<RuntimeReady>(_ => RequestPanels());
        router.Register<DebugGetPanelsResult>(OnPanelsReceived);
        router.Register<DebugPanelsChanged>(_ => RequestPanels());
        router.Register<DebugValues>(OnValuesReceived);
        router.Register<RenderGraphSnapshot>(OnRenderGraphSnapshotReceived);
        router.Register<StaleRevision>(_ => RequestPanels());
        router.Register<DebugOverlayChanged>(OnOverlayChanged);
        Toolbar.Attach(router);
        if (_channel?.IsConnected == true)
        {
            RequestPanels();
        }
    }

    /// <summary>定義を取り直す（<c>DebugGetPanels</c>）。つながっていないときは何もしない。</summary>
    public void RequestPanels()
    {
        Send(Envelope.Create(EnvelopeKind.Query, DebugGetPanels.MessageType, new DebugGetPanels()));
    }

    partial void OnSelectedPanelChanged(DebugPanelViewModel? value)
    {
        if (!_rebuilding)
        {
            Subscribe();
        }
    }

    /// <summary>
    /// 定義を受け取って、パネルを作り直す。選んでいたパネルは、同じ名前があれば選んだまま。
    /// 定義の形が正しくないパネルは、作らずに飛ばす（残りは作る）。
    /// </summary>
    internal void OnPanelsReceived(DebugGetPanelsResult result)
    {
        var selectedName = SelectedPanel?.Name;
        _rebuilding = true;
        // 作り直しても、Render Graph Viewer の Live / Paused と表示の設定を引き継ぐ（ランタイムは Paused のままなので）。
        var viewerStates = Panels.ToDictionary(
            panel => panel.Name,
            panel => panel.Widgets.OfType<RenderGraphViewerViewModel>().Select(viewer => (viewer.IsLive, viewer.ShowCulled, viewer.PassFilter)).ToList());
        foreach (var old in Panels.Concat(_instances.Values))
        {
            old.Dispose();
        }
        Panels.Clear();
        _instances.Clear();
        _definitions.Clear();
        SelectedPanel = null;
        Revision = result.Revision;
        if (result.Definitions is JsonArray definitions)
        {
            foreach (var definition in definitions.OfType<JsonObject>())
            {
                try
                {
                    var panel = new DebugPanelViewModel(definition, SendSetWidget, SendInvoke, SendRenderGraphLive);
                    if (_latestRenderGraph is { } latest)
                    {
                        // 定義より先に届いた情報（ランタイムは、構成が変わったときだけ送る）を、作ったばかりの画面に当てる。
                        panel.ApplyRenderGraphSnapshot(latest);
                    }
                    if (viewerStates.TryGetValue(panel.Name, out var states))
                    {
                        // 情報を当てたあとで Paused にする（先に止めると、表が空のままになる）。Paused は SetRenderGraphLive で
                        // ランタイムにも伝わるので、ランタイムの状態と合う。
                        var viewers = panel.Widgets.OfType<RenderGraphViewerViewModel>().ToList();
                        for (var index = 0; index < viewers.Count && index < states.Count; index++)
                        {
                            viewers[index].ShowCulled = states[index].ShowCulled;
                            viewers[index].PassFilter = states[index].PassFilter;
                            viewers[index].IsLive = states[index].IsLive;
                        }
                    }
                    Panels.Add(panel);
                    _definitions[panel.Name] = definition;
                }
                catch (InvalidDataException)
                {
                    continue;
                }
                catch (JsonException)
                {
                    continue;
                }
            }
        }
        SelectedPanel = Panels.FirstOrDefault(panel => panel.Name == selectedName) ?? Panels.FirstOrDefault();
        foreach (var name in _extraSubscriptions.Keys)
        {
            CreateInstance(name);
        }
        _rebuilding = false;
        // 定義が変わったので、購読を送り直す（ランタイムは、購読を受けたらすぐ値を送る）。
        Subscribe();
    }

    internal void OnValuesReceived(DebugValues message)
    {
        // 古い定義の値は、今のウィジェットに合わないので捨てる。
        if (message.Revision != Revision || message.Values is not JsonObject values)
        {
            return;
        }
        foreach (var (panelName, panelValues) in values)
        {
            if (panelValues is JsonObject widgetValues)
            {
                FindPanel(panelName)?.ApplyValues(widgetValues);
            }
        }
        ValuesApplied?.Invoke(this, EventArgs.Empty);
    }

    /// <summary>
    /// <c>RenderGraphSnapshot</c> を、Render Graph Viewer に当てる。ランタイムは構成が変わったときだけ送るので、最新のものを
    /// 持っておき、あとから作った画面にも当てる。形が正しくない情報は捨てる。
    /// </summary>
    internal void OnRenderGraphSnapshotReceived(RenderGraphSnapshot message)
    {
        RenderGraphSnapshotModel snapshot;
        try
        {
            snapshot = RenderGraphSnapshotModel.Parse(new JsonObject
            {
                ["passes"] = message.Passes?.DeepClone(),
                ["resources"] = message.Resources?.DeepClone(),
                ["accesses"] = message.Accesses?.DeepClone(),
            });
        }
        catch (InvalidDataException)
        {
            return;
        }
        _latestRenderGraph = snapshot;
        foreach (var panel in Panels)
        {
            panel.ApplyRenderGraphSnapshot(snapshot);
        }
    }

    // "<パネル名>@<購読の ID>" なら、そのパネルの定義から、名前だけを変えたインスタンスを作る（定義がまだ無ければ作らない）。
    private void CreateInstance(string panelName)
    {
        var at = panelName.IndexOf('@', StringComparison.Ordinal);
        if (at <= 0 || at == panelName.Length - 1 || _instances.ContainsKey(panelName) ||
            !_definitions.TryGetValue(panelName[..at], out var definition))
        {
            return;
        }
        var copy = (JsonObject)definition.DeepClone();
        copy["name"] = panelName;
        try
        {
            _instances[panelName] = new DebugPanelViewModel(copy, SendSetWidget, SendInvoke, SendRenderGraphLive);
        }
        catch (InvalidDataException)
        {
        }
        catch (JsonException)
        {
        }
    }

    private void Subscribe()
    {
        var panels = new List<string>();
        if (_isVisible && SelectedPanel is { } selected)
        {
            panels.Add(selected.Name);
        }
        panels.AddRange(_extraSubscriptions.Keys.Where(name => !panels.Contains(name)));
        Send(Envelope.Create(EnvelopeKind.Command, DebugSubscribe.MessageType, new DebugSubscribe { Panels = panels }));
    }

    /// <summary>パネルの外（Scene View のクリックなど）から、ウィジェットの値を <c>DebugSetWidget</c> で書く。</summary>
    public void SetWidgetValue(string panelName, string widgetId, JsonNode? value)
    {
        SendSetWidget(panelName, widgetId, value);
    }

    private void SendSetWidget(string panelName, string widgetId, JsonNode? value)
    {
        var message = new DebugSetWidget { Panel = panelName, Widget = widgetId, Revision = Revision, Value = value };
        Send(Envelope.Create(EnvelopeKind.Command, DebugSetWidget.MessageType, message));
    }

    private void SendRenderGraphLive(bool live)
    {
        Send(Envelope.Create(EnvelopeKind.Command, SetRenderGraphLive.MessageType, new SetRenderGraphLive { Live = live }));
    }

    private void SendInvoke(string panelName, string widgetId)
    {
        var message = new DebugInvoke { Panel = panelName, Widget = widgetId, Revision = Revision };
        Send(Envelope.Create(EnvelopeKind.Command, DebugInvoke.MessageType, message));
    }

    private void Send(Envelope envelope)
    {
        if (_channel?.IsConnected == true)
        {
            _channel.Send(envelope);
        }
    }
}
