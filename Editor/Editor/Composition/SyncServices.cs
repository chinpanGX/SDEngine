using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Composition;

/// <summary>
/// ランタイムとの同期の組み立て。同期、編集の送り手、ギズモを作り、接続と再生につなぐ。
/// 破棄はしない。窓が、ファイル監視やイベントの受け手との順番を決めて破棄する。
/// </summary>
internal sealed class SyncServices
{
    /// <param name="uiContext">同期の応答を UI のスレッドへ戻すための文脈。</param>
    public SyncServices(
        RuntimeConnectionManager connection, SceneDocument scene, SchemaDocument schema, UndoStack undo, AssetServices assets,
        RuntimeEventRouter events, PlaybackViewModel playback, LogStore logs, SynchronizationContext uiContext)
    {
        // ランタイムとの同期:編集の命令に epoch と seq を付けて送り、Ack と digest でずれを見つけて全体を送り直す。
        // 全体送りは、ランタイムの RuntimeReady のあとに始める（接続の管理に渡す。始めるのは App が connection.Start() を呼んだとき）。
        // 編集の命令（EditCommandBuilder）も、この同期のチャネルへ送る。同期の警告（digest のずれなど）は LogStore に入れる。
        Session = new SyncSession(connection.Channel, scene, schema, new CompositeSyncDocumentSource(new VolumeProfileSyncSource(assets.Profiles), new MaterialSyncSource(assets.Materials), new RenderPipelineAssetSyncSource(assets.PipelineDocument)), context: uiContext);
        Session.WarningRaised += message => logs.AddEditorEntry(LogLevel.Warning, message);
        Edits = new EditCommandBuilder(scene, Session);
        // Material の編集は DocPatch / DocSet でランタイムへ送る。
        Materials = new MaterialSyncBridge(assets.Materials, Session);
        // シーンの環境の編集と Undo は DocPatch で送る。
        EnvironmentSender = new EnvironmentEditSender(scene, Session);
        // Render Pipeline Asset の編集と Undo は、DocPatch（参照は DocSet）でランタイムへ送る。
        if (assets.PipelineDocument is not null)
        {
            PipelineSender = new RenderPipelineAssetEditSender(assets.PipelineDocument, Session);
        }
        // ギズモのドラッグ:ランタイムが先に動かして見せた Transform を、1 回の Undo にする。ドラッグ中は digest の確認を止める。
        Gizmo = new GizmoSession(scene, undo, Session, dragging => Session.IsDragging = dragging);
        Gizmo.Attach(events);
        Gizmo.AttachConnection(connection);
        connection.AttachSync(Session);
        // 再生の停止のあとの全体送りと、再生状態ごとの digest の判定。
        playback.AttachSync(Session);
    }

    public SyncSession Session { get; }

    public EditCommandBuilder Edits { get; }

    public MaterialSyncBridge Materials { get; }

    public EnvironmentEditSender EnvironmentSender { get; }

    /// <summary>Render Pipeline Asset の編集の送り手。Render Pipeline Asset を読めなかったときは null。</summary>
    public RenderPipelineAssetEditSender? PipelineSender { get; }

    public GizmoSession Gizmo { get; }
}
