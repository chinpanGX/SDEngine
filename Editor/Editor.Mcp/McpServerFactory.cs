using ModelContextProtocol.Protocol;
using ModelContextProtocol.Server;

namespace SDEngine.Editor.Mcp;

/// <summary>サーバーの設定を 1 か所で作る。exe とテストが同じ設定を使う。</summary>
public static class McpServerFactory
{
    /// <summary>MCP でクライアントに知らせるサーバーの名前。</summary>
    public const string ServerName = "sdengine";

    /// <summary><paramref name="projectRoot"/> のプロジェクトを扱うサーバーの設定。</summary>
    public static McpServerOptions CreateOptions(string projectRoot)
    {
        var version = typeof(McpServerFactory).Assembly.GetName().Version?.ToString() ?? "0.0.0";
        return new McpServerOptions
        {
            ServerInfo = new Implementation { Name = ServerName, Version = version },
            ToolCollection = McpTools.Create(projectRoot),
        };
    }

    /// <summary>
    /// 起動の引数を解釈する。成功したら、プロジェクトのフォルダの絶対パスを返す。
    /// 失敗したら null を返し、<paramref name="error"/> に理由を書く。
    /// </summary>
    public static string? ResolveProject(string[] args, TextWriter error)
    {
        var project = Directory.GetCurrentDirectory();
        for (var i = 0; i < args.Length; i++)
        {
            if (args[i] == "--project" && i + 1 < args.Length)
            {
                project = Path.GetFullPath(args[++i]);
                continue;
            }

            error.WriteLine($"Editor.Mcp: 知らない引数です: {args[i]}。使い方: Editor.Mcp [--project <フォルダ>]");
            return null;
        }

        if (!Directory.Exists(Path.Combine(project, "Assets")))
        {
            error.WriteLine($"Editor.Mcp: プロジェクトのフォルダに Assets/ がありません: {project}");
            return null;
        }

        return project;
    }
}
