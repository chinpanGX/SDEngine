using ModelContextProtocol.Server;

namespace SDEngine.Editor.Mcp;

/// <summary>サーバーに見せるツールの登録の入口。</summary>
public static class McpTools
{
    /// <summary>
    /// ツールの一覧を作る。空の一覧でも渡すのは、<c>initialize</c> でツールの機能を知らせるため
    /// （一覧が null だと、SDK はツールの機能を返さない）。
    /// </summary>
    public static McpServerPrimitiveCollection<McpServerTool> Create(string projectRoot)
    {
        _ = projectRoot;
        return [];
    }
}
