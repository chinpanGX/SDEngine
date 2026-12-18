using System.Runtime.InteropServices;

namespace SDEngine.Editor.Core.Scripts;

/// <summary>スクリプトのビルドに使う、Visual Studio Build Tools の cl.exe と link.exe。</summary>
/// <param name="ClPath">Arm64 向けの cl.exe のフルパス。</param>
/// <param name="LinkPath">Arm64 向けの link.exe のフルパス。</param>
/// <param name="Environment">vcvars が作る環境変数（INCLUDE、LIB、PATH など）。cl.exe と link.exe はこれで動かす。</param>
public sealed record BuildTools(string ClPath, string LinkPath, IReadOnlyDictionary<string, string> Environment);

/// <summary>Build Tools を探す。テストでは、無いことにする探し手に差し替える。</summary>
public interface IBuildToolsLocator
{
    /// <summary>見つからないときは null。</summary>
    BuildTools? Locate();
}

/// <summary>vswhere で、C++ の Arm64 のツールを持つ Visual Studio（Build Tools を含む）を探す。</summary>
public sealed class VswhereBuildToolsLocator : IBuildToolsLocator
{
    private const string Arm64ToolsComponent = "Microsoft.VisualStudio.Component.VC.Tools.ARM64";

    private readonly string _vswherePath;
    // vcvars の実行には数秒かかるので、1 つの探し手では 1 回だけ探す。
    private readonly Lazy<BuildTools?> _tools;

    public VswhereBuildToolsLocator(string? vswherePath = null)
    {
        _vswherePath = vswherePath ?? DefaultVswherePath;
        _tools = new Lazy<BuildTools?>(Find);
    }

    /// <summary>Visual Studio Installer が vswhere.exe を置く場所。</summary>
    public static string DefaultVswherePath => Path.Combine(
        System.Environment.GetFolderPath(System.Environment.SpecialFolder.ProgramFilesX86),
        "Microsoft Visual Studio", "Installer", "vswhere.exe");

    public BuildTools? Locate() => _tools.Value;

    private BuildTools? Find()
    {
        if (!File.Exists(_vswherePath))
        {
            return null;
        }

        var query = ToolProcess.Run(_vswherePath,
            ["-latest", "-products", "*", "-requires", Arm64ToolsComponent, "-property", "installationPath"]);
        var installPath = query.Output.Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
            .FirstOrDefault();
        if (query.ExitCode != 0 || string.IsNullOrEmpty(installPath))
        {
            return null;
        }

        // 出力は Arm64 だけ。ホストが x64 のときは、x64 で動いて Arm64 を出すツールを使う。
        var hostIsArm64 = RuntimeInformation.OSArchitecture == Architecture.Arm64;
        var vcvars = Path.Combine(installPath, "VC", "Auxiliary", "Build",
            hostIsArm64 ? "vcvarsarm64.bat" : "vcvarsamd64_arm64.bat");
        if (!File.Exists(vcvars))
        {
            return null;
        }

        // vcvars が決める INCLUDE と LIB（Windows SDK と MSVC の場所）を、そのまま cl.exe と link.exe に渡す。
        var vars = ToolProcess.RunCommandLine("cmd.exe", $"/d /s /c \"\"{vcvars}\" >nul && set\"");
        if (vars.ExitCode != 0)
        {
            return null;
        }

        var env = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var line in vars.Output.Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
        {
            var eq = line.IndexOf('=', 1);
            if (eq > 0)
            {
                env[line[..eq]] = line[(eq + 1)..];
            }
        }

        if (!env.TryGetValue("VCToolsInstallDir", out var vcTools))
        {
            return null;
        }

        var bin = Path.Combine(vcTools, "bin", hostIsArm64 ? "HostARM64" : "HostX64", "arm64");
        var cl = Path.Combine(bin, "cl.exe");
        var link = Path.Combine(bin, "link.exe");
        return File.Exists(cl) && File.Exists(link) ? new BuildTools(cl, link, env) : null;
    }
}
