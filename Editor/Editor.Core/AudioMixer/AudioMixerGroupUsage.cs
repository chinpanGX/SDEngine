using System.Globalization;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.AudioMixer;

/// <summary>使っているグループを消す前の確認。</summary>
public interface IAudioMixerDeletePrompt
{
    /// <param name="groupName">消すグループの名前。子孫の名前は入れない。</param>
    /// <param name="openCount">開いているシーンと Prefab の、参照の数。</param>
    /// <param name="closedCount">ほかのファイルの、参照の数（ファイルの数ではない）。</param>
    /// <returns>偽なら、何も消さない。</returns>
    bool Confirm(string groupName, int openCount, int closedCount);
}

public readonly record struct AudioMixerUsageCount(int Open, int Closed);

/// <summary>
/// Audio Source の Output が、Audio Mixer のグループを指している数を数える。開いているものは、Output を空にするコマンドも作る。
/// 参照の数え方と、Output に入れる値は、ここだけに書く。
/// </summary>
public sealed partial class AudioMixerGroupUsage(SceneDocument scene, PrefabStage? prefabStage, AssetDatabase database, LogStore logs)
{
    private const string AudioSource = "AudioSource";
    private const string Output = "output";

    /// <summary>参照を数える。読めないファイルかフォルダが 1 つでもあれば、Console に警告を 1 件出して null。</summary>
    public AudioMixerUsageCount? Count(AssetGuid mixer, IReadOnlySet<long> groups)
    {
        var open = OpenDocuments().Sum(document => Sources(document, mixer, groups).Count());
        var assets = database.FullPath(database.AssetsFolder);
        var current = assets;
        try
        {
            var closed = 0;
            foreach (var file in Directory.EnumerateFiles(assets, "*", SearchOption.AllDirectories))
            {
                // 開いているものは、メモリ上の値で数えた。ファイルでも数えると、同じ参照を 2 回数える。
                if (!IsSceneOrPrefab(file) || IsSameFile(file, scene.FilePath) || IsSameFile(file, prefabStage?.ScenePath))
                {
                    continue;
                }
                current = file;
                closed += OutputPattern().Matches(File.ReadAllText(file)).Count(match =>
                    match.Groups["guid"].Value == mixer.ToString()
                    && long.TryParse(match.Groups["id"].Value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var id)
                    && groups.Contains(id));
            }
            return new AudioMixerUsageCount(open, closed);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            // 数えられないまま消すと、使っているグループが確認なしで消える。
            var relative = Path.GetRelativePath(database.Root, current).Replace('\\', '/');
            logs.AddEditorEntry(LogLevel.Warning, $"Audio Mixer のグループを削除できません（{relative} を読めません: {exception.Message}）");
            return null;
        }
    }

    /// <summary>開いているものの Output を空にするコマンド。まだ実行しない。無ければ空。</summary>
    public IReadOnlyList<IUndoableCommand> ClearOpenOutputs(AssetGuid mixer, IReadOnlySet<long> groups)
    {
        return OpenDocuments()
            .SelectMany(document => Sources(document, mixer, groups)
                .Select(entity => (IUndoableCommand)SetFieldsCommand.Create(document, entity.Id, AudioSource, (Output, null))))
            .ToList();
    }

    /// <summary>
    /// Output を空にしたあとに呼ぶ。Prefab を開いているあいだなら、閉じたときにシーンの履歴を捨てさせる
    /// （前の履歴の Undo で、消えたグループの参照が戻るのを防ぐ）。
    /// </summary>
    public void DiscardStashedHistory()
    {
        prefabStage?.DiscardSceneHistory();
    }

    // Prefab のインスタンスで Output を上書きした参照は、propertyPath、value、objectReference の 3 行で書かれる。これも数える。
    [GeneratedRegex(@"(?:m_Output:|propertyPath:\s*m_Output[ \t]*\r?\n\s*value:[^\n]*\n\s*objectReference:)\s*\{\s*fileID:\s*(?<id>-?\d+)\s*,\s*guid:\s*(?<guid>[0-9a-f]{32})")]
    private static partial Regex OutputPattern();

    // Prefab を開いているあいだの退避しているシーンも、閉じると戻るので、開いているものに入れる。
    private IEnumerable<SceneDocument> OpenDocuments()
    {
        yield return scene;
        if (prefabStage?.StashedScene is { } stashed)
        {
            yield return stashed;
        }
    }

    private static IEnumerable<EntityData> Sources(SceneDocument document, AssetGuid mixer, IReadOnlySet<long> groups)
    {
        return document.Entities().Where(entity =>
            entity.FindComponent(AudioSource)?.Get(Output) is JsonObject reference
            && reference["guid"] is JsonValue guid && guid.TryGetValue<string>(out var text) && text == mixer.ToString()
            && SchemaValueCheck.TryGetNumber(reference["fileID"], out var id) && groups.Contains((long)id)).ToList();
    }

    private static bool IsSceneOrPrefab(string file)
    {
        var extension = Path.GetExtension(file);
        return extension.Equals(".scene", StringComparison.OrdinalIgnoreCase) || extension.Equals(".prefab", StringComparison.OrdinalIgnoreCase);
    }

    private static bool IsSameFile(string file, string? other)
    {
        return other is not null && string.Equals(Path.GetFullPath(file), Path.GetFullPath(other), StringComparison.OrdinalIgnoreCase);
    }
}
