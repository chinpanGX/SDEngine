using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;

namespace SDEngine.Editor.Tests.Debugger;

/// <summary>Rendering Debugger の ViewModel を、偽の窓口とイベントの受け手につないで作る（FR-DBG-01）。</summary>
internal sealed class DebuggerFixture
{
    private DebuggerFixture(FakeRuntimeChannel channel, RuntimeEventRouter router, RenderingDebuggerViewModel debugger)
    {
        Channel = channel;
        Router = router;
        Debugger = debugger;
    }

    public FakeRuntimeChannel Channel { get; }

    public RuntimeEventRouter Router { get; }

    public RenderingDebuggerViewModel Debugger { get; }

    /// <summary>共有のテスト用データ（Tests/Data/Debugger/）を読む。</summary>
    public static string ReadTestData(string fileName)
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "Debugger", fileName));
    }

    /// <summary>つながっていて、まだ定義を取っていない状態。</summary>
    public static DebuggerFixture Create()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var router = new RuntimeEventRouter(channel);
        var debugger = new RenderingDebuggerViewModel(channel);
        debugger.Attach(router);
        return new DebuggerFixture(channel, router, debugger);
    }

    /// <summary>
    /// パネルの定義（1 つのパネルのオブジェクト、またはその配列の JSON）を、<c>DebugGetPanelsResult</c> で受け取った状態。
    /// </summary>
    public static RenderingDebuggerViewModel WithDefinitions(string definitionsJson, int revision = 1)
    {
        var fixture = Create();
        fixture.ReceiveDefinitions(definitionsJson, revision);
        return fixture.Debugger;
    }

    public static DebuggerFixture CreateWithDefinitions(string definitionsJson, int revision = 1)
    {
        var fixture = Create();
        fixture.ReceiveDefinitions(definitionsJson, revision);
        return fixture;
    }

    public void ReceiveDefinitions(string definitionsJson, int revision = 1)
    {
        var node = JsonNode.Parse(definitionsJson)!;
        var array = node is JsonArray existing ? existing : new JsonArray(node);
        var message = new DebugGetPanelsResult { Revision = revision, Definitions = array };
        Channel.RaiseMessage(Envelope.Create(EnvelopeKind.Response, DebugGetPanelsResult.MessageType, message));
    }

    /// <summary>ランタイムの <c>RenderGraphSnapshot</c> イベント（本文は passes、resources、accesses の 3 つの配列）を受け取る。</summary>
    public void ReceiveRenderGraphSnapshot(string snapshotJson)
    {
        var body = (JsonObject)JsonNode.Parse(snapshotJson)!;
        var message = new RenderGraphSnapshot
        {
            Passes = body["passes"]?.DeepClone(),
            Resources = body["resources"]?.DeepClone(),
            Accesses = body["accesses"]?.DeepClone(),
        };
        Channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RenderGraphSnapshot.MessageType, message));
    }

    public void ReceiveValues(string valuesJson, int revision = 1)
    {
        var message = new DebugValues { Revision = revision, Values = JsonNode.Parse(valuesJson) };
        Channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, DebugValues.MessageType, message));
    }
}
