using System.Text;
using System.Text.Json.Nodes;

namespace SDEngine.Editor.Cli;

/// <summary>シーンの操作（グループを書かないときの動詞）。</summary>
public static class SceneVerbs
{
    /// <summary><c>save &lt;シーン&gt;</c>: 読み込んで何も変えずに保存する（古い形は今の形にして書く）。</summary>
    public static JsonNode Save(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, result) = context.LoadScene(source);
        var written = context.SaveScene(scene, source);
        return new JsonObject
        {
            ["path"] = context.Display(written),
            ["migrated"] = result.Migrated,
        };
    }

    /// <summary><c>check &lt;シーン&gt;</c>: ファイルを変えずに読み、保存したときに元と同じバイト列になるかを返す。</summary>
    public static JsonNode Check(CliContext context, CliArguments arguments)
    {
        var source = context.Resolve(arguments.Positionals[0]);
        var (scene, result) = context.LoadScene(source);
        var saved = new UTF8Encoding(false).GetBytes(context.SceneSerializer.Serialize(scene));
        var roundTrip = saved.AsSpan().SequenceEqual(File.ReadAllBytes(source));
        return new JsonObject
        {
            ["path"] = context.Display(source),
            ["entities"] = result.EntityCount,
            ["migrated"] = result.Migrated,
            ["roundTrip"] = roundTrip,
        };
    }
}
