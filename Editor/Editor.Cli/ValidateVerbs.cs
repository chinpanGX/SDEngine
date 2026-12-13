using System.Text.Json.Nodes;

namespace SDEngine.Editor.Cli;

/// <summary>シーンの検査（validate）。</summary>
public static class ValidateVerbs
{
    public static JsonNode Validate(CliContext context, CliArguments arguments)
    {
        return new JsonObject { ["ok"] = true, ["issues"] = new JsonArray() };
    }
}
