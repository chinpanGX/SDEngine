using System.Diagnostics;
using SDEngine.Editor.Core.Scripts;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>
/// スクリプトのビルドを試す一時プロジェクト。
/// エンジンの DLL のビルドに頼らずにリンクまで確かめるため、小さな偽のエンジンの DLL とそのインポートライブラリを、
/// 同じ Build Tools で作る。
/// </summary>
public sealed class ScriptTestProject : IDisposable
{
    /// <summary>偽のエンジンのヘッダ。スクリプトは、これを include して、偽のエンジンの関数を呼ぶ。</summary>
    public const string EngineHeaderName = "SDEngineStub.h";

    // vcvars の実行に数秒かかるので、テストの間で 1 つの探し手を使い回す。
    private static readonly VswhereBuildToolsLocator s_locator = new();

    private readonly DirectoryInfo _dir = Directory.CreateTempSubdirectory("sd-script");

    public string Root => _dir.FullName;

    public string AssetsDir => Path.Combine(Root, "Assets");

    public string OutputDir => Path.Combine(Root, "Library", "ScriptAssemblies");

    public static IBuildToolsLocator Locator => s_locator;

    public void Dispose()
    {
        _dir.Delete(true);
    }

    /// <summary>Assets の下にファイルを書き、そのフルパスを返す。</summary>
    public string Write(string relativePath, string content)
    {
        var path = Path.GetFullPath(Path.Combine(AssetsDir, relativePath));
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, content.ReplaceLineEndings("\n"));
        return path;
    }

    /// <summary>
    /// 偽のエンジンを作り、それを使うビルドの環境を返す。
    /// <paramref name="abiStamp"/>（16 進の 16 桁）を渡すと、エンジンの版の印を export する。
    /// もう一度呼ぶと、ヘッダはそのままで、インポートライブラリだけを作り直す。
    /// </summary>
    public ScriptBuildEnvironment CreateEngineStub(string? abiStamp = null)
    {
        var tools = s_locator.Locate()
            ?? throw new InvalidOperationException("このテストには、Visual Studio Build Tools（C++ の Arm64）が要ります。");
        var engineDir = Path.Combine(Root, "Engine");
        var includeDir = Path.Combine(engineDir, "include");
        Directory.CreateDirectory(includeDir);
        var header = Path.Combine(includeDir, EngineHeaderName);
        // 書き直すと時刻が進み、ヘッダを読む .cpp がコンパイルし直しになる。印だけを変えたいテストのために、残す。
        if (!File.Exists(header))
        {
            File.WriteAllText(header, "#pragma once\nextern \"C\" __declspec(dllimport) int SdEngineStubVersion();\n");
        }
        var source = Path.Combine(engineDir, "SDEngineStub.cpp");
        File.WriteAllText(source, "extern \"C\" __declspec(dllexport) int SdEngineStubVersion() { return 1; }\n"
            + (abiStamp is null ? "" : $"extern \"C\" __declspec(dllexport) void SDEngineAbi_{abiStamp}() {{}}\n"));

        var obj = Path.Combine(engineDir, "SDEngineStub.obj");
        var lib = Path.Combine(engineDir, "SDEngine.lib");
        RunTool(tools, tools.ClPath, ["/nologo", "/c", "/MDd", "/Fo" + obj, source]);
        RunTool(tools, tools.LinkPath,
            ["/nologo", "/DLL", "/MACHINE:ARM64", "/OUT:" + Path.Combine(engineDir, "SDEngine.dll"), "/IMPLIB:" + lib, obj]);
        return new ScriptBuildEnvironment([includeDir], lib, ScriptBuildConfiguration.Debug);
    }

    private static void RunTool(BuildTools tools, string exe, IEnumerable<string> args)
    {
        var info = new ProcessStartInfo(exe)
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            CreateNoWindow = true,
        };
        foreach (var arg in args)
        {
            info.ArgumentList.Add(arg);
        }

        foreach (var (key, value) in tools.Environment)
        {
            info.Environment[key] = value;
        }

        using var process = Process.Start(info)!;
        var error = process.StandardError.ReadToEndAsync();
        var output = process.StandardOutput.ReadToEnd();
        process.WaitForExit();
        if (process.ExitCode != 0)
        {
            throw new InvalidOperationException($"偽のエンジンを作れませんでした: {output}{error.Result}");
        }
    }
}
