using System.Diagnostics;
using System.Text;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>cl.exe と link.exe を直に呼んで、スクリプトの DLL を 1 つずつ作る。</summary>
public sealed class ScriptCompiler(BuildTools tools, ScriptBuildEnvironment environment)
{
    /// <summary>
    /// <paramref name="assembly"/> の .cpp に共通の cl.exe の引数（.cpp と出力の指定を除く）。
    /// エンジンの C++ の設定（Cpp.Common.props）に合わせる。
    /// </summary>
    public IReadOnlyList<string> CompileArguments(ScriptAssembly assembly)
    {
        var debug = environment.Configuration == ScriptBuildConfiguration.Debug;
        var args = new List<string>
        {
            "/nologo", "/c", "/std:c++23", "/permissive-", "/EHsc", "/W4", "/utf-8", "/Z7",
            debug ? "/Od" : "/O2",
            debug ? "/MDd" : "/MD",
            "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX",
            debug ? "/D_DEBUG" : "/DNDEBUG",
            // 登録するコンポーネントに「スクリプト」の印を付ける。印が無いと、スクリプトの型の schema に出ない。
            "/DSDENGINE_SCRIPT",
        };
        if (assembly.IsTestAssembly)
        {
            // スクリプトが、テストのときだけ要るコードを、この印で切り替えられるようにする。
            args.Add("/DSDENGINE_TEST_ASSEMBLY");
        }
        args.Add($"/D{assembly.ApiMacro}=__declspec(dllexport)");
        args.AddRange(assembly.References.Select(r => $"/D{ApiMacroName.For(r)}=__declspec(dllimport)"));
        args.AddRange(environment.IncludeDirectories.Select(dir => "/I" + dir));
        return args;
    }

    /// <summary>.cpp を 1 つコンパイルし、include したファイルの一覧を <paramref name="dependencies"/> に書く。</summary>
    public ToolResult Compile(ScriptAssembly assembly, string source, string obj, string dependencies)
    {
        var commandLine = CompileCommandLine(assembly, source, obj, dependencies);
        return ToolProcess.Run(commandLine[0], commandLine.Skip(1), tools.Environment);
    }

    /// <summary>
    /// <see cref="Compile"/> が実行するコマンドライン。先頭は cl.exe のパス。
    /// compile_commands.json にも同じものを書き、clangd が実際のビルドと同じ設定で読むようにする。
    /// </summary>
    public IReadOnlyList<string> CompileCommandLine(ScriptAssembly assembly, string source, string obj, string dependencies)
        => [tools.ClPath, .. CompileArguments(assembly), "/Fo" + obj, "/sourceDependencies", dependencies, source];

    /// <summary>link.exe の引数。参照する DLL のインポートライブラリは、DLL が何も出さないときは作られないので、あるものだけ渡す。</summary>
    public IReadOnlyList<string> LinkArguments(string dll, string importLibrary, IEnumerable<string> objects,
        IEnumerable<string> referenceLibraries)
    {
        var debug = environment.Configuration == ScriptBuildConfiguration.Debug;
        var args = new List<string>
        {
            "/nologo", "/DLL", "/MACHINE:ARM64", "/DEBUG", debug ? "/INCREMENTAL:NO" : "/OPT:REF",
            "/OUT:" + dll, "/IMPLIB:" + importLibrary,
        };
        args.AddRange(objects);
        args.Add(environment.EngineLibrary);
        if (ScriptBuildEnvironment.FindEngineAbiLinkOption(environment.EngineLibrary) is { } abiOption)
        {
            args.Add(abiOption);
        }
        args.AddRange(referenceLibraries);
        return args;
    }

    public ToolResult Link(IReadOnlyList<string> arguments) => ToolProcess.Run(tools.LinkPath, arguments, tools.Environment);
}

/// <summary>ツールの終了コードと、標準出力と標準エラーを合わせた出力。</summary>
public sealed record ToolResult(int ExitCode, string Output);

internal static class ToolProcess
{
    public static ToolResult Run(string exe, IEnumerable<string> args, IReadOnlyDictionary<string, string>? environment = null)
    {
        var info = CreateStartInfo(exe);
        foreach (var arg in args)
        {
            info.ArgumentList.Add(arg);
        }

        if (environment is not null)
        {
            foreach (var (key, value) in environment)
            {
                info.Environment[key] = value;
            }
        }

        return Run(info);
    }

    /// <summary>cmd.exe は引数の \" の書き方を読まないので、コマンドラインをそのまま渡す。</summary>
    public static ToolResult RunCommandLine(string exe, string commandLine)
    {
        var info = CreateStartInfo(exe);
        info.Arguments = commandLine;
        return Run(info);
    }

    private static ProcessStartInfo CreateStartInfo(string exe)
        => new(exe)
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            CreateNoWindow = true,
            // 出力は UTF-8 として読む。システムのコードページが UTF-8 でない PC では、日本語のメッセージが化けることがある。
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };

    private static ToolResult Run(ProcessStartInfo info)
    {
        using var process = Process.Start(info) ?? throw new InvalidOperationException($"'{info.FileName}' を起動できませんでした。");
        var error = process.StandardError.ReadToEndAsync();
        var output = process.StandardOutput.ReadToEnd();
        process.WaitForExit();
        return new ToolResult(process.ExitCode, output + error.Result);
    }
}
