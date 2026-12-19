namespace SDEngine.Editor.Core.Scripts;

/// <summary>スクリプトの DLL の 1 つ。</summary>
/// <param name="Name">DLL の名前。</param>
/// <param name="Asmdef">asmdef のパス。<c>Assembly-Cpp</c> では null。</param>
/// <param name="References">参照する DLL の名前。</param>
/// <param name="Sources">この DLL に入る <c>.cpp</c> のフルパス（順序つき）。</param>
/// <param name="Headers">この DLL に入る <c>.h</c> のフルパス（順序つき）。</param>
/// <param name="IsTestAssembly">テスト用のアセンブリか。真なら、ゲームの実行では読まない DLL になる。</param>
public sealed record ScriptAssembly(
    string Name,
    string? Asmdef,
    IReadOnlyList<string> References,
    IReadOnlyList<string> Sources,
    IReadOnlyList<string> Headers,
    bool IsTestAssembly = false)
{
    /// <summary>export と import を切り替えるマクロの名前。</summary>
    public string ApiMacro => ApiMacroName.For(Name);
}

/// <summary>スクリプトを DLL に分け、参照される DLL を先にする順に並べた結果。</summary>
public sealed class ScriptAssemblyGraph
{
    public const string DefaultAssemblyName = "Assembly-Cpp";

    private ScriptAssemblyGraph(IReadOnlyList<ScriptAssembly> assemblies, IReadOnlyList<ScriptBuildError> errors)
    {
        Assemblies = assemblies;
        Errors = errors;
    }

    /// <summary>参照される DLL を先にした、ビルドする順の DLL。エラーがあるときの順は保証しない。</summary>
    public IReadOnlyList<ScriptAssembly> Assemblies { get; }

    public IReadOnlyList<ScriptBuildError> Errors { get; }

    public bool Succeeded => Errors.Count == 0;

    /// <summary>スクリプトのフォルダ（プロジェクトの <c>Assets/</c>）の下を調べて、DLL に分ける。</summary>
    public static ScriptAssemblyGraph Load(string scriptRoot)
    {
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(scriptRoot));
        var errors = new List<ScriptBuildError>();

        // DLL の名前はファイル名になる。Windows のファイル名は大文字と小文字を区別しないので、名前の比べも区別しない。
        var byName = new Dictionary<string, AsmdefFile>(StringComparer.OrdinalIgnoreCase);
        var ownerByDir = new Dictionary<string, AsmdefFile>(StringComparer.OrdinalIgnoreCase);
        foreach (var path in EnumerateFiles(root, AsmdefFile.Extension))
        {
            var asmdef = ReadAsmdef(path, errors);
            var dir = Path.GetDirectoryName(path)!;
            if (ownerByDir.TryGetValue(dir, out var sameDir))
            {
                errors.Add(new ScriptBuildError(path, 0,
                    $"1 つのフォルダに asmdef が 2 つあります: '{sameDir.Name}' と '{asmdef.Name}'。"));
                continue;
            }

            // 名前で弾いた asmdef も、下のスクリプトを親の DLL に入れないために、フォルダの持ち主として残す。
            ownerByDir[dir] = asmdef;
            if (string.Equals(asmdef.Name, DefaultAssemblyName, StringComparison.OrdinalIgnoreCase))
            {
                errors.Add(new ScriptBuildError(path, 0,
                    $"DLL の名前 '{asmdef.Name}' が、asmdef の無いスクリプトの DLL '{DefaultAssemblyName}' と重複しています。"));
            }
            else if (byName.TryGetValue(asmdef.Name, out var first))
            {
                errors.Add(new ScriptBuildError(path, 0,
                    $"DLL の名前 '{asmdef.Name}' が重複しています: {first.FilePath} と {path}。"));
            }
            else
            {
                byName[asmdef.Name] = asmdef;
            }
        }

        var references = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
        // Assembly-Cpp は asmdef が無く byName に入らないので、そこへの参照は別に覚える。
        var referencesDefault = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var asmdef in byName.Values)
        {
            var valid = new List<string>();
            foreach (var reference in asmdef.References)
            {
                if (string.Equals(reference, DefaultAssemblyName, StringComparison.OrdinalIgnoreCase))
                {
                    // テスト用のアセンブリだけは、asmdef の無いスクリプトをテストするために参照できる。
                    if (asmdef.IsTestAssembly)
                    {
                        referencesDefault.Add(asmdef.Name);
                        continue;
                    }

                    errors.Add(new ScriptBuildError(asmdef.FilePath, 0,
                        $"DLL '{asmdef.Name}' は '{DefaultAssemblyName}' を参照できません。"));
                }
                else if (byName.TryGetValue(reference, out var target))
                {
                    // ゲームの DLL がテスト用の DLL に頼ると、テスト用の DLL を読まないゲームの実行で読めなくなる。
                    if (target.IsTestAssembly && !asmdef.IsTestAssembly)
                    {
                        errors.Add(new ScriptBuildError(asmdef.FilePath, 1,
                            $"DLL '{asmdef.Name}' は、テスト用の DLL '{target.Name}' を参照できません。"));
                        continue;
                    }

                    // 名前は asmdef のファイル名の綴りにそろえる。ビルドの出力の名前と合わせるため。
                    if (!valid.Contains(target.Name, StringComparer.OrdinalIgnoreCase))
                    {
                        valid.Add(target.Name);
                    }
                }
                else
                {
                    errors.Add(new ScriptBuildError(asmdef.FilePath, 0,
                        $"DLL '{asmdef.Name}' が参照する DLL '{reference}' がありません。"));
                }
            }

            references[asmdef.Name] = valid;
        }

        var sources = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
        var headers = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
        AssignFiles(root, ".cpp", ownerByDir, byName, sources);
        AssignFiles(root, ".h", ownerByDir, byName, headers);

        var hasDefault = sources.TryGetValue(DefaultAssemblyName, out var defaultSources);
        if (!hasDefault)
        {
            foreach (var name in referencesDefault.Order(StringComparer.Ordinal))
            {
                errors.Add(new ScriptBuildError(byName[name].FilePath, 0,
                    $"DLL '{name}' が参照する DLL '{DefaultAssemblyName}' がありません。"));
            }
        }

        var ordered = SortByReferences(byName, references, errors)
            .Select(name => new ScriptAssembly(
                name,
                byName[name].FilePath,
                hasDefault && referencesDefault.Contains(name) ? [.. references[name], DefaultAssemblyName] : references[name],
                sources.GetValueOrDefault(name) ?? [],
                headers.GetValueOrDefault(name) ?? [],
                byName[name].IsTestAssembly))
            .ToList();

        // Assembly-Cpp はテスト用でない DLL をすべて参照し、テスト用の DLL から参照される。そのため、この 2 つの間でビルドする。
        var assemblies = ordered.Where(a => !a.IsTestAssembly).ToList();

        // asmdef の無いスクリプトが無ければ、空の DLL は作らない。
        if (hasDefault)
        {
            assemblies.Add(new ScriptAssembly(
                DefaultAssemblyName,
                null,
                byName.Values.Where(a => !a.IsTestAssembly).Select(a => a.Name).Order(StringComparer.Ordinal).ToList(),
                defaultSources!,
                headers.GetValueOrDefault(DefaultAssemblyName) ?? []));
        }

        assemblies.AddRange(ordered.Where(a => a.IsTestAssembly));
        return new ScriptAssemblyGraph(assemblies, errors);
    }

    private static AsmdefFile ReadAsmdef(string path, List<ScriptBuildError> errors)
    {
        try
        {
            return AsmdefFile.Read(path);
        }
        catch (Exception ex) when (ex is InvalidDataException or IOException or UnauthorizedAccessException)
        {
            errors.Add(new ScriptBuildError(path, 0, ex.Message));

            // 読めない asmdef も DLL としては残す。下のスクリプトが親の DLL に紛れて、別のエラーを生まないため。
            return new AsmdefFile(Path.GetFileNameWithoutExtension(path), path, []);
        }
    }

    private static IEnumerable<string> EnumerateFiles(string root, string extension)
    {
        return Directory.EnumerateFiles(root, "*" + extension, SearchOption.AllDirectories)
            .Where(p => string.Equals(Path.GetExtension(p), extension, StringComparison.OrdinalIgnoreCase))
            .Order(StringComparer.Ordinal);
    }

    private static void AssignFiles(
        string root,
        string extension,
        Dictionary<string, AsmdefFile> ownerByDir,
        Dictionary<string, AsmdefFile> byName,
        Dictionary<string, List<string>> into)
    {
        foreach (var file in EnumerateFiles(root, extension))
        {
            var owner = FindNearestAsmdef(root, Path.GetDirectoryName(file)!, ownerByDir);
            string name;
            if (owner is null)
            {
                name = DefaultAssemblyName;
            }
            else if (byName.TryGetValue(owner.Name, out var registered) && registered == owner)
            {
                name = owner.Name;
            }
            else
            {
                // 名前の重複で DLL にならなかった asmdef の下。エラーは asmdef の側で出している。
                continue;
            }

            if (!into.TryGetValue(name, out var list))
            {
                into[name] = list = [];
            }

            list.Add(file);
        }
    }

    private static AsmdefFile? FindNearestAsmdef(string root, string dir, Dictionary<string, AsmdefFile> ownerByDir)
    {
        for (var current = dir; current is not null; current = Path.GetDirectoryName(current))
        {
            if (ownerByDir.TryGetValue(current, out var owner))
            {
                return owner;
            }

            if (string.Equals(current, root, StringComparison.OrdinalIgnoreCase))
            {
                break;
            }
        }

        return null;
    }

    /// <summary>深さ優先の帰りがけ順で、参照される DLL を先に並べる。戻る辺を見つけたら、循環のエラーにする。</summary>
    private static List<string> SortByReferences(
        Dictionary<string, AsmdefFile> byName,
        Dictionary<string, List<string>> references,
        List<ScriptBuildError> errors)
    {
        var order = new List<string>();
        var done = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var path = new List<string>();

        void Visit(string name)
        {
            if (done.Contains(name))
            {
                return;
            }

            var onPath = path.FindIndex(n => string.Equals(n, name, StringComparison.OrdinalIgnoreCase));
            if (onPath >= 0)
            {
                var cycle = path.Skip(onPath).Append(name);
                errors.Add(new ScriptBuildError(byName[name].FilePath, 0,
                    $"DLL の参照が循環しています: {string.Join(" -> ", cycle)}。"));
                return;
            }

            path.Add(name);
            foreach (var reference in references[name].Order(StringComparer.Ordinal))
            {
                Visit(reference);
            }

            path.RemoveAt(path.Count - 1);
            done.Add(name);
            order.Add(name);
        }

        foreach (var name in byName.Keys.Order(StringComparer.Ordinal))
        {
            Visit(name);
        }

        return order;
    }
}
