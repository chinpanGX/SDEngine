using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Debugger;

namespace SDEngine.Editor.Tests.Debugger;

/// <summary>共有のテスト用データ（Tests/Data/）を、Tests/Data からの相対パスで読む。</summary>
internal static class TestData
{
    public static string Read(string relativePath)
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", relativePath));
    }
}

/// <summary>共有のスナップショット（C++ の RenderGraphSnapshotTests が確かめる JSON と同じファイル）から、画面の元になる ViewModel を作る。</summary>
internal static class RenderGraphViewerFixture
{
    public const string SharedSnapshotPath = "Debugger/render_graph_snapshot.json";

    public static RenderGraphViewerViewModel Create(string snapshotJson)
    {
        var viewer = new RenderGraphViewerViewModel();
        viewer.Apply(RenderGraphSnapshotModel.Parse(snapshotJson));
        return viewer;
    }
}

/// <summary>ViewModel を通さずに、JSON から直接読んだ期待値。ViewModel の行と比べる。</summary>
internal sealed class RenderGraphFixture
{
    private readonly JsonObject _json;

    private RenderGraphFixture(JsonObject json)
    {
        _json = json;
    }

    public static RenderGraphFixture ExpectedFrom(string relativePath)
    {
        return new RenderGraphFixture((JsonObject)JsonNode.Parse(TestData.Read(relativePath))!);
    }

    public IReadOnlyList<string> PassNames =>
        ((JsonArray)_json["passes"]!).Select(pass => pass!["name"]!.GetValue<string>()).ToList();

    public RenderGraphAccess Access(string resource, string pass)
    {
        var access = ((JsonArray)_json["accesses"]!)
            .FirstOrDefault(item => item!["resource"]!.GetValue<string>() == resource && item["pass"]!.GetValue<string>() == pass);
        return access?["kind"]!.GetValue<string>() switch
        {
            "R" => RenderGraphAccess.Read,
            "W" => RenderGraphAccess.Write,
            "RW" => RenderGraphAccess.ReadWrite,
            _ => RenderGraphAccess.None,
        };
    }

    /// <summary>共有のスナップショットに、使われるパスを 1 つ足したもの。</summary>
    public static RenderGraphSnapshotModel SnapshotWithExtraPass(string name)
    {
        var json = (JsonObject)JsonNode.Parse(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath))!;
        var passes = (JsonArray)json["passes"]!;
        passes.Add(new JsonObject { ["name"] = name, ["order"] = passes.Count, ["queue"] = "Graphics", ["culled"] = false });
        return RenderGraphSnapshotModel.Parse(json.ToJsonString());
    }
}
