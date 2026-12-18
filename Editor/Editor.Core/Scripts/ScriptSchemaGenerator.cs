using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// スクリプトの型の schema.json を、Runtime.exe に書かせる。
/// 型とフィールドを知っているのは、スクリプトの DLL を読んだランタイムだけなので、ウィンドウも GPU も使わない形で起こして書かせる。
/// </summary>
/// <param name="runtimeExePath">Runtime.exe のフルパス。</param>
/// <param name="run">exe を起こして終わるまで待つところ。テストが差し替える。</param>
public sealed class ScriptSchemaGenerator(string runtimeExePath, Func<string, IReadOnlyList<string>, ToolResult>? run = null)
{
    private readonly Func<string, IReadOnlyList<string>, ToolResult> _run = run ?? ((exe, args) => ToolProcess.Run(exe, args));

    /// <summary>プロジェクトの schema.json を書き直す。書けなかったときは、その理由のエラーを返す。</summary>
    public ScriptBuildError? Generate(string projectDir)
    {
        var schemaPath = SchemaDocument.ProjectSchemaPath(projectDir);
        ToolResult result;
        try
        {
            result = _run(runtimeExePath, ["--project-dir", projectDir, "--emit-script-schema", schemaPath]);
        }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception or InvalidOperationException)
        {
            // Runtime.exe が無い、起こせない。
            result = new ToolResult(-1, e.Message);
        }

        return result.ExitCode == 0
            ? null
            : new ScriptBuildError(schemaPath, 0,
                $"スクリプトの型情報（schema.json）を書けませんでした（{runtimeExePath}、終了コード {result.ExitCode}）: {result.Output.Trim()}");
    }
}
