using System.Diagnostics;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// 開いている、入力と物理の設定、書き出すシーンの一覧、会社名と製品名の設定、VRM のマテリアル、Render Pipeline Asset の文書の置き場。ファイルごとに 1 つの文書を持ち、未保存の一覧に載せる。
/// パスは、どれも絶対パス。
/// </summary>
/// <param name="pipeline">使っている Render Pipeline Asset。最初の登録は、呼ぶ側が済ませておく。</param>
/// <param name="database">GUID の表。書き出すシーンの一覧が、シーンの今のパスを引く。プロジェクトが無ければ null。</param>
public sealed class OpenAssetDocuments(
    DirtyAssetTracker tracker, IRuntimeChannel channel, RenderPipelineAssetDocument? pipeline, AssetDatabase? database)
{
    private readonly Dictionary<string, InputManagerAssetDocument> _inputManagers = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, PhysicsManagerAssetDocument> _physicsManagers = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, EditorBuildSettingsDocument> _editorBuildSettings = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, ProjectSettingsDocument> _projectSettings = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, PhysicsMaterialDocument> _physicsMaterials = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, AudioMixerDocument> _audioMixers = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, AnimatorControllerDocument> _animatorControllers = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, (VrmMaterialOverrides Document, VrmMaterialSyncBridge Bridge)> _vrms = new(StringComparer.OrdinalIgnoreCase);
    private bool _pipelineClosed;

    /// <summary>
    /// 入力の設定の <c>.asset</c> を開く。別の種類の <c>.asset</c> と、読めないときは null。
    /// Runtime はファイルの変更を監視して読み直すので、送り手は作らない。
    /// </summary>
    public InputManagerAssetDocument? OpenInputManager(string fullPath)
    {
        return OpenSettings(_inputManagers, fullPath, InputManagerAssetSerializer.TryReadFile, "入力の設定");
    }

    /// <summary>物理の設定の <c>.asset</c> を開く。決まりは <see cref="OpenInputManager"/> と同じ。</summary>
    public PhysicsManagerAssetDocument? OpenPhysicsManager(string fullPath)
    {
        return OpenSettings(_physicsManagers, fullPath, PhysicsManagerAssetSerializer.TryReadFile, "物理の設定");
    }

    /// <summary>書き出すシーンの一覧の <c>.asset</c> を開く。決まりは <see cref="OpenInputManager"/> と同じ。</summary>
    public EditorBuildSettingsDocument? OpenEditorBuildSettings(string fullPath)
    {
        return OpenSettings(
            _editorBuildSettings, fullPath, path => EditorBuildSettingsSerializer.TryReadFile(path, database), "書き出すシーンの一覧");
    }

    /// <summary>すでに開いている、書き出すシーンの一覧。開いていなければ、開かずに null。</summary>
    public EditorBuildSettingsDocument? FindEditorBuildSettings(string fullPath)
    {
        return _editorBuildSettings.GetValueOrDefault(Path.GetFullPath(fullPath));
    }

    /// <summary>会社名、製品名、版の <c>.asset</c> を開く。決まりは <see cref="OpenInputManager"/> と同じ。</summary>
    public ProjectSettingsDocument? OpenProjectSettings(string fullPath)
    {
        return OpenSettings(_projectSettings, fullPath, ProjectSettingsSerializer.TryReadFile, "プロジェクトの設定");
    }

    /// <summary>
    /// Physics Material を開く。読めないときは null（壊れたファイルを、既定の値で上書きしないため）。
    /// Runtime はファイルの変更を監視して読み直すので、送り手は作らない。
    /// </summary>
    public PhysicsMaterialDocument? OpenPhysicsMaterial(string fullPath)
    {
        return OpenSettings(_physicsMaterials, fullPath, PhysicsMaterialSerializer.ReadFile, "Physics Material ");
    }

    /// <summary><see cref="Close"/> が Audio Mixer の文書を閉じたあとに、文書ごとに 1 回出す。未保存の一覧から外したあとに出す。</summary>
    public event Action<AudioMixerDocument>? AudioMixerClosed;

    /// <summary>Audio Mixer を開く。決まりは <see cref="OpenPhysicsMaterial"/> と同じ。</summary>
    public AudioMixerDocument? OpenAudioMixer(string fullPath)
    {
        return OpenSettings(_audioMixers, fullPath, AudioMixerSerializer.ReadFile, "Audio Mixer ");
    }

    /// <summary>すでに開いている Audio Mixer。開いていなければ、開かずに null。</summary>
    public AudioMixerDocument? FindAudioMixer(string fullPath)
    {
        return _audioMixers.GetValueOrDefault(Path.GetFullPath(fullPath));
    }

    /// <summary><see cref="Close"/> が Animator Controller の文書を閉じたあとに、文書ごとに 1 回出す。未保存の一覧から外したあとに出す。</summary>
    public event Action<AnimatorControllerDocument>? AnimatorControllerClosed;

    /// <summary>
    /// 開いている文書が、ファイルを保存したか、動かされたとき。引数は、そのファイルの絶対パス。
    /// ファイル監視が、自分の書き込みを外部の変更とみなさないための控えに使う。
    /// </summary>
    public event Action<string>? FileWritten;

    /// <summary>Animator Controller を開く。決まりは <see cref="OpenPhysicsMaterial"/> と同じ。</summary>
    public AnimatorControllerDocument? OpenAnimatorController(string fullPath)
    {
        var isOpen = _animatorControllers.ContainsKey(Path.GetFullPath(fullPath));
        var document = OpenSettings(_animatorControllers, fullPath, AnimatorControllerSerializer.ReadFile, "Animator Controller ");
        if (document is not null && !isOpen)
        {
            // パスは、動かしたあとに替わる。保存したときのパスを読む。
            document.Saved += (_, _) => FileWritten?.Invoke(document.Path!);
        }
        return document;
    }

    /// <summary>すでに開いている Animator Controller。開いていなければ、開かずに null。</summary>
    public AnimatorControllerDocument? FindAnimatorController(string fullPath)
    {
        return _animatorControllers.GetValueOrDefault(Path.GetFullPath(fullPath));
    }

    /// <summary>
    /// ファイルかフォルダを動かしたあとに、<paramref name="from"/> と同じか、その下の Animator Controller の文書のパスを移す。
    /// 文書は同じものを使い続けるので、未保存の編集と Undo の履歴が残る。先のパスに別の文書が残っていれば、それを先に閉じる。
    /// </summary>
    public void MoveAnimatorControllers(string from, string to)
    {
        var root = Path.GetFullPath(from);
        var destination = Path.GetFullPath(to);
        var moved = _animatorControllers.Where(pair => AssetDatabase.IsSameOrUnder(pair.Key, root)).ToList();
        // 先に全部を外す。大文字と小文字だけの変更では、先の鍵が元の鍵と同じとみなされ、自分を閉じてしまう。
        foreach (var (key, _) in moved)
        {
            _animatorControllers.Remove(key);
        }
        foreach (var (key, document) in moved)
        {
            var path = destination + key[root.Length..];
            if (_animatorControllers.Remove(path, out var stale))
            {
                CloseAnimatorController(stale);
            }
            _animatorControllers.Add(path, document);
            document.MoveTo(path);
            // 出さないと、ファイル監視が新しいファイルを外部の変更とみなし、未保存の編集があるときに確認が出る。
            FileWritten?.Invoke(path);
        }
    }

    /// <summary>VRM のマテリアルの上書きを開く。VRM ごとに、文書と送り手を 1 つだけ持つ。</summary>
    public VrmMaterialOverrides OpenVrm(string fullPath)
    {
        var key = Path.GetFullPath(fullPath);
        if (!_vrms.TryGetValue(key, out var opened))
        {
            var document = new VrmMaterialOverrides(key, tracker);
            opened = (document, new VrmMaterialSyncBridge(document, channel));
            _vrms.Add(key, opened);
        }
        return opened.Document;
    }

    /// <summary>
    /// 使っている Render Pipeline Asset。別のファイルなら null。閉じたあとは、ファイルが戻っていれば同じ文書に読み直し、無いか読めなければ null。
    /// </summary>
    public RenderPipelineAssetDocument? OpenPipeline(string fullPath)
    {
        if (pipeline?.Path is not { } path || !IsSameFile(path, fullPath))
        {
            return null;
        }
        if (!_pipelineClosed)
        {
            return pipeline;
        }
        try
        {
            if (!File.Exists(path))
            {
                return null;
            }
            var loaded = RenderPipelineAssetSerializer.ReadFile(path);
            // 送り手と同期の元が同じ文書を持ち続けているので、文書は替えずに中身だけを移す。
            pipeline.Extras.Clear();
            pipeline.Extras.AddRange(loaded.Extras);
            pipeline.KeyOrder.Clear();
            pipeline.KeyOrder.AddRange(loaded.KeyOrder);
            pipeline.Load(loaded.Values);
        }
        catch (Exception exception) when (exception is RenderPipelineAssetException or IOException or UnauthorizedAccessException)
        {
            Trace.TraceError($"Render Pipeline Asset を読めない: {path}: {exception.Message}");
            return null;
        }
        tracker.Register(pipeline);
        _pipelineClosed = false;
        return pipeline;
    }

    /// <summary>
    /// パスと同じか、その下のファイルの文書を閉じる（保存でファイルが戻らないようにする）。Render Pipeline Asset は、
    /// 今の値で描き続けるため、未保存の一覧から外すだけにする。
    /// </summary>
    public void Close(string fullPath)
    {
        var root = Path.GetFullPath(fullPath);
        CloseSettings(_inputManagers, root);
        CloseSettings(_physicsManagers, root);
        CloseSettings(_editorBuildSettings, root);
        CloseSettings(_projectSettings, root);
        CloseSettings(_physicsMaterials, root);
        foreach (var key in _audioMixers.Keys.Where(key => AssetDatabase.IsSameOrUnder(key, root)).ToList())
        {
            _audioMixers.Remove(key, out var mixer);
            tracker.Unregister(mixer!);
            AudioMixerClosed?.Invoke(mixer!);
        }
        foreach (var key in _animatorControllers.Keys.Where(key => AssetDatabase.IsSameOrUnder(key, root)).ToList())
        {
            _animatorControllers.Remove(key, out var controller);
            CloseAnimatorController(controller!);
        }
        foreach (var key in _vrms.Keys.Where(key => AssetDatabase.IsSameOrUnder(key, root)).ToList())
        {
            _vrms.Remove(key, out var vrm);
            vrm.Bridge.Dispose();
            tracker.Unregister(vrm.Document);
        }
        if (pipeline?.Path is { } path && AssetDatabase.IsSameOrUnder(Path.GetFullPath(path), root))
        {
            tracker.Unregister(pipeline);
            _pipelineClosed = true;
        }
    }

    private TDocument? OpenSettings<TDocument>(
        Dictionary<string, TDocument> documents, string fullPath, Func<string, TDocument?> tryRead, string label)
        where TDocument : class, ISavableAsset
    {
        var key = Path.GetFullPath(fullPath);
        if (documents.TryGetValue(key, out var opened))
        {
            return opened;
        }
        try
        {
            if (tryRead(key) is not { } document)
            {
                return null;
            }
            documents.Add(key, document);
            tracker.Register(document);
            return document;
        }
        catch (Exception exception) when (exception is InputManagerAssetException or PhysicsManagerAssetException
            or PhysicsMaterialException or AudioMixerException or AnimatorControllerException or EditorBuildSettingsException or ProjectSettingsException or IOException or UnauthorizedAccessException)
        {
            Trace.TraceError($"{label}を読めない: {key}: {exception.Message}");
            return null;
        }
    }

    private void CloseSettings<TDocument>(Dictionary<string, TDocument> documents, string root)
        where TDocument : class, ISavableAsset
    {
        foreach (var key in documents.Keys.Where(key => AssetDatabase.IsSameOrUnder(key, root)).ToList())
        {
            documents.Remove(key, out var document);
            tracker.Unregister(document!);
        }
    }

    private void CloseAnimatorController(AnimatorControllerDocument document)
    {
        tracker.Unregister(document);
        AnimatorControllerClosed?.Invoke(document);
    }

    private static bool IsSameFile(string left, string right)
    {
        return string.Equals(Path.GetFullPath(left), Path.GetFullPath(right), StringComparison.OrdinalIgnoreCase);
    }
}
