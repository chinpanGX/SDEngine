using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.SceneView;
using SDEngine.Editor.Shell;

namespace SDEngine.Editor.Composition;

/// <summary>
/// ランタイムの接続まわりの組み立て。接続状態の表示、ハングの検知、イベントの受け手、選択の共有、ログをつなぐ。
/// 破棄はしない。窓が、ほかの部品との順番を決めて破棄する。
/// </summary>
internal sealed class RuntimeServices
{
    /// <param name="uiContext">UI のスレッドへ戻すための文脈。窓が 1 つだけ作って、同期の組み立てにも同じものを渡す。</param>
    public RuntimeServices(
        RuntimeConnectionManager connection, SceneDocument scene, SelectionService selection, LogStore logs,
        SceneViewViewModel sceneView, PlaybackViewModel playback, StatusBarViewModel statusBar, SynchronizationContext uiContext,
        SchemaDocument schema)
    {
        // 接続状態をステータスバーの中央につなぐ。
        new ConnectionStatusViewModel(connection).ConnectTo(statusBar);
        // ランタイムが止まったとき、ハングしたときの表示は、Scene View のパネルの中に出す。ハングの検知は、ランタイムの心拍を見る。
        // どちらも、自動では何もしない（再起動、強制終了は利用者がボタンで選ぶ）。
        HangDetector = new HangDetector(TimeProvider.System, () => connection.Process, new DebuggerProbe());
        HangDetector.Attach(connection.Channel);
        Stopped = new RuntimeStoppedViewModel(connection, HangDetector, uiContext);
        sceneView.RuntimeStopped = Stopped;

        // ランタイムからのイベントを種類ごとの受け手に渡す。ピッキング、ギズモの受け手は、それぞれの要件が足す。
        Events = new RuntimeEventRouter(connection.Channel);
        new StatsHandler(statusBar).Attach(Events);
        playback.Attach(Events);
        // 再生中にシステムが変えた値: Inspector の表示だけに使う。停止したら捨てる。
        PlayValues = new PlayValueStore();
        PlayValues.Attach(Events, playback);
        // 再生中の木: Hierarchy の表示だけに使う。停止したら捨てる。
        PlayHierarchy = new PlayHierarchyStore(scene, selection, schema);
        PlayHierarchy.Attach(Events, playback);
        // 再生中に選んだエンティティの値: Inspector の表示と、再生中だけあるエンティティの編集に使う。
        PlayEntity = new PlayEntityStore(PlayHierarchy, scene, selection, schema, connection.Channel, TimeProvider.System, uiContext);
        PlayEntity.Attach(Events);
        PlayValues.Connect(PlayEntity);
        UiDrivenRects = new UiDrivenRectStore();
        UiDrivenRects.Attach(Events);
        // Scene View: 入れ物の HWND をランタイムに渡し、子ウィンドウが受けたフォーカスと Ctrl+Z を受ける。パネルを閉じても、持ち続ける。
        sceneView.Attach(Events, new WpfEditorFocus(new FocusedTextCommitter()));
        // 選択の共有:消えたエンティティを選択から外し、選択の変更を SetSelection でランタイムへ送る（つながっていないあいだは送らず、つないだとき送り直す）。
        // 再生中だけあるエンティティは、編集中のシーンに無くても選んだままにする。
        SelectionPruner = new SelectionPruner(scene, selection, PlayHierarchy.Document.Contains);
        SelectionSync = new SelectionSync(selection, connection.Channel);
        // ログ:ランタイムの LogBatch を LogStore に足し、一番新しい 1 件をステータスバーの左に出す。
        new LogBatchHandler(logs).Attach(Events);
        logs.EntryAdded += entry => statusBar.SetLatestLog(entry.Level.ToString(), FirstLine(entry.Message));
        if (logs.Latest is { } latest)
        {
            statusBar.SetLatestLog(latest.Level.ToString(), FirstLine(latest.Message));
        }
    }

    public HangDetector HangDetector { get; }

    public RuntimeStoppedViewModel Stopped { get; }

    public RuntimeEventRouter Events { get; }

    public PlayValueStore PlayValues { get; }

    public PlayHierarchyStore PlayHierarchy { get; }

    public PlayEntityStore PlayEntity { get; }

    /// <summary>並べる部品が決めた Rect Transform の値。停止しても捨てない。</summary>
    public UiDrivenRectStore UiDrivenRects { get; }

    public SelectionPruner SelectionPruner { get; }

    public SelectionSync SelectionSync { get; }

    // ステータスバーは 1 行なので、複数行のメッセージ（シェーダのエラーなど）は最初の行だけ出す。
    private static string FirstLine(string message)
    {
        var end = message.IndexOfAny(['\r', '\n']);
        return end < 0 ? message : message[..end];
    }
}
