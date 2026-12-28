namespace SDEngine.Editor.Core.Scripts;

/// <summary>スクリプトのビルドの結果。</summary>
/// <param name="Errors">ビルドエラー。空なら成功。</param>
/// <param name="CompiledSources">このビルドでコンパイルした .cpp のフルパス。</param>
public sealed record ScriptBuildResult(IReadOnlyList<ScriptBuildError> Errors, IReadOnlyList<string> CompiledSources)
{
    public bool Succeeded => Errors.Count == 0;
}

/// <summary>
/// プロジェクトのスクリプトを、<c>Library/ScriptAssemblies/</c> に DLL としてビルドする。
/// テスト用のアセンブリの DLL は、<c>Library/TestAssemblies/</c> に出す。
/// </summary>
/// <param name="schemaGenerator">ビルドが通ったあとに、スクリプトの型の schema.json を書かせるところ。null なら書かない。</param>
public sealed class ScriptBuilder(
    IBuildToolsLocator locator, ScriptBuildEnvironment environment, ScriptSchemaGenerator? schemaGenerator = null)
{
    public const string BuildToolsMissingMessage =
        "Visual Studio Build Tools（C++ の Arm64 のツール）が見つかりません。"
        + "Visual Studio Installer で「C++ によるデスクトップ開発」と「MSVC の ARM64 のビルドツール」を入れてください。";

    /// <summary>プロジェクトの中の、スクリプトの DLL の出力先。</summary>
    public static string OutputDirectory(string projectDir) => Path.Combine(projectDir, "Library", "ScriptAssemblies");

    /// <summary>プロジェクトの中の、テスト用の DLL の出力先。ゲームの実行が読まないように、フォルダを分ける。</summary>
    public static string TestOutputDirectory(string projectDir) => Path.Combine(projectDir, "Library", "TestAssemblies");

    public ScriptBuildResult Build(string projectDir)
    {
        var assetsDir = Path.Combine(projectDir, "Assets");
        if (!Directory.Exists(assetsDir))
        {
            return new ScriptBuildResult([], []);
        }

        var graph = ScriptAssemblyGraph.Load(assetsDir);
        if (!graph.Succeeded)
        {
            return new ScriptBuildResult(graph.Errors, []);
        }

        var assemblies = graph.Assemblies.Where(a => a.Sources.Count > 0).ToList();
        var outDir = OutputDirectory(projectDir);
        var testOutDir = TestOutputDirectory(projectDir);
        RemoveStaleOutputs(outDir, assemblies.Where(a => !a.IsTestAssembly));
        RemoveStaleOutputs(testOutDir, assemblies.Where(a => a.IsTestAssembly));
        if (assemblies.Count == 0)
        {
            return new ScriptBuildResult([], []);
        }

        var tools = locator.Locate();
        if (tools is null)
        {
            return new ScriptBuildResult([new ScriptBuildError("", 0, BuildToolsMissingMessage)], []);
        }

        var compiler = new ScriptCompiler(tools, environment);
        var outDirs = graph.Assemblies.ToDictionary(
            a => a.Name, a => a.IsTestAssembly ? testOutDir : outDir, StringComparer.OrdinalIgnoreCase);
        var fullAssetsDir = Path.GetFullPath(assetsDir);
        // コンパイルしない（最新の）.cpp やエラーで止まった後の .cpp も補完できるよう、ビルドの前に全部を書く。
        CompileCommandsWriter.Write(projectDir,
            assemblies.SelectMany(assembly => assembly.Sources.Select(source =>
            {
                var (obj, dependencies) = ObjectPaths(ObjectDirectory(outDirs[assembly.Name], assembly), fullAssetsDir, source);
                return new CompileCommand(Path.GetFullPath(projectDir), source,
                    compiler.CompileCommandLine(assembly, source, obj, dependencies));
            })));

        var compiled = new List<string>();
        foreach (var assembly in assemblies)
        {
            var errors = BuildAssembly(compiler, assembly, fullAssetsDir, outDirs, compiled);
            // 後の DLL は、この DLL のインポートライブラリを要ることがあるので、ここで止める。
            if (errors.Count > 0)
            {
                return new ScriptBuildResult(errors, compiled);
            }
        }

        // コンパイルが無かったビルドでも書く。前の実行が途中で止まって、DLL より古い schema.json が残っていることがあるため。
        if (schemaGenerator is null)
        {
            return new ScriptBuildResult([], compiled);
        }
        if (schemaGenerator.Generate(projectDir) is { } schemaError)
        {
            return new ScriptBuildResult([schemaError], compiled);
        }
        // コンポーネントの型の名前は、DLL を読んで書いた型情報からしか分からないので、ビルドの最後に確かめる。
        return new ScriptBuildResult(CheckComponentHeaders(projectDir), compiled);
    }

    /// <summary>
    /// スクリプトのコンポーネントの型ごとに、型の名前と同じ名前の <c>.h</c> が <c>Assets/</c> にちょうど 1 つあるかを確かめる。
    /// 型の名前は、ビルドのあとに書いたスクリプトの型情報から取る。型情報がまだ無いプロジェクトは、エラーなし。
    /// </summary>
    public static IReadOnlyList<ScriptBuildError> CheckComponentHeaders(string projectDir)
    {
        var schemaPath = Schema.SchemaDocument.ProjectSchemaPath(projectDir);
        var assetsDir = Path.Combine(projectDir, "Assets");
        if (!File.Exists(schemaPath) || !Directory.Exists(assetsDir))
        {
            return [];
        }
        Schema.SchemaDocument schema;
        try
        {
            schema = Schema.SchemaDocument.Parse(File.ReadAllText(schemaPath));
        }
        catch (Exception e) when (e is System.Text.Json.JsonException or InvalidDataException or IOException)
        {
            return [new ScriptBuildError(schemaPath, 0, $"スクリプトの型情報（schema.json）を読めません: {e.Message}")];
        }
        var headers = Directory.EnumerateFiles(assetsDir, "*" + ScriptTypeMap.HeaderExtension, SearchOption.AllDirectories)
            .Select(path => Path.GetRelativePath(projectDir, path).Replace('\\', '/'));
        return ScriptTypeMap.Check(schema.Components.Select(component => component.TypeName), headers);
    }

    private List<ScriptBuildError> BuildAssembly(ScriptCompiler compiler, ScriptAssembly assembly, string assetsDir,
        Dictionary<string, string> outDirs, List<string> compiled)
    {
        var outDir = outDirs[assembly.Name];
        var objDir = ObjectDirectory(outDir, assembly);
        Directory.CreateDirectory(objDir);
        var compileStamp = Path.Combine(objDir, "compile.args");
        // エンジンの版の印も控えに入れる。印が変わったのに obj を使い回すと、古いヘッダで作った obj に新しい印が付く。
        var compileArgs = string.Join('\n', compiler.CompileArguments(assembly)
            .Append("abi:" + ScriptBuildEnvironment.FindEngineAbiLinkOption(environment.EngineLibrary)));
        var forceCompile = IncrementalState.ArgumentsChanged(compileStamp, compileArgs);

        var errors = new List<ScriptBuildError>();
        var objects = new List<string>();
        foreach (var source in assembly.Sources)
        {
            var (obj, dependencies) = ObjectPaths(objDir, assetsDir, source);
            objects.Add(obj);
            if (!forceCompile && IncrementalState.IsObjectUpToDate(source, obj, dependencies))
            {
                continue;
            }

            Directory.CreateDirectory(Path.GetDirectoryName(obj)!);
            // 失敗したときに古い obj が残ると、次のビルドで最新に見えてしまう。
            File.Delete(obj);
            compiled.Add(source);
            var result = compiler.Compile(assembly, source, obj, dependencies);
            if (result.ExitCode != 0)
            {
                errors.AddRange(ErrorsOf(result, source));
            }
        }

        if (errors.Count > 0)
        {
            return errors;
        }

        File.WriteAllText(compileStamp, compileArgs);

        var dll = Path.Combine(outDir, assembly.Name + ".dll");
        var importLibrary = Path.Combine(outDir, assembly.Name + ".lib");
        var referenceLibraries = assembly.References
            .Select(r => Path.Combine(outDirs[r], r + ".lib"))
            .Where(File.Exists)
            .ToList();
        var linkArgs = compiler.LinkArguments(dll, importLibrary, objects, referenceLibraries);
        // DLL は Debug と Release で同じ場所に出る。控えを構成ごとに分けると、別の構成の DLL を最新とみなしてしまう。
        // 控えを DLL と同じく 1 つにして、構成を切り替えたら（obj のパスが変わるので）必ずリンクし直す。
        var linkStamp = Path.Combine(outDir, "obj", assembly.Name + ".link.args");
        var linkText = string.Join('\n', linkArgs);
        var inputs = objects.Append(environment.EngineLibrary).Concat(referenceLibraries);
        if (IncrementalState.IsOutputUpToDate(dll, inputs, linkStamp, linkText))
        {
            return errors;
        }

        File.Delete(linkStamp);
        var link = compiler.Link(linkArgs);
        if (link.ExitCode != 0)
        {
            return ErrorsOf(link, "").ToList();
        }

        File.WriteAllText(linkStamp, linkText);
        return errors;
    }

    /// <summary>
    /// <paramref name="outDir"/> の DLL のうち、そこに出すアセンブリのものでない DLL を、インポートライブラリと一緒に消す。
    /// asmdef を消したり、名前やテスト用かどうかを変えたりしたあとに、古い DLL が読まれないようにするため。
    /// </summary>
    private static void RemoveStaleOutputs(string outDir, IEnumerable<ScriptAssembly> assemblies)
    {
        if (!Directory.Exists(outDir))
        {
            return;
        }

        var names = assemblies.Select(a => a.Name).ToHashSet(StringComparer.OrdinalIgnoreCase);
        foreach (var dll in Directory.GetFiles(outDir, "*.dll"))
        {
            if (!names.Contains(Path.GetFileNameWithoutExtension(dll)))
            {
                File.Delete(dll);
                File.Delete(Path.ChangeExtension(dll, ".lib"));
            }
        }
    }

    /// <summary>構成ごとに分けて、Debug と Release を切り替えても互いの obj を使わないようにする。</summary>
    private string ObjectDirectory(string outDir, ScriptAssembly assembly)
        => Path.Combine(outDir, "obj", environment.Configuration.ToString(), assembly.Name);

    /// <summary>フォルダを写して、別のフォルダの同じ名前の .cpp がぶつからないようにする。</summary>
    private static (string Obj, string Dependencies) ObjectPaths(string objDir, string assetsDir, string source)
    {
        var relative = Path.GetRelativePath(assetsDir, source);
        return (Path.Combine(objDir, Path.ChangeExtension(relative, ".obj")), Path.Combine(objDir, relative + ".json"));
    }

    /// <summary>失敗したのにエラーの行が読めないときも、出力をそのまま 1 件のエラーにして失敗を伝える。</summary>
    private static IEnumerable<ScriptBuildError> ErrorsOf(ToolResult result, string file)
    {
        var errors = CompilerOutputParser.Parse(result.Output);
        return errors.Count > 0 ? errors : [new ScriptBuildError(file, 0, result.Output.Trim())];
    }
}
