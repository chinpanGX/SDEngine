using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.AudioMixer;

/// <summary>Snapshot の一覧の 1 行。</summary>
public sealed record AudioMixerSnapshotRow(long FileId, string Name, bool IsStart, bool IsSelected);

/// <summary>名前を付けた値の一覧の 1 行。</summary>
/// <param name="Index">アセットの一覧の添字（同じ名前が 2 つあっても引ける）。</param>
/// <param name="Target">名前が指すもの。音量なら「グループ」、加工の項目なら「グループ / 加工 / 項目」。</param>
public sealed record AudioMixerExposedRow(int Index, string Name, string Target);

/// <summary>
/// Audio Mixer のパネルの中身。Project で選んだ <c>.mixer</c> を出す。<c>.mixer</c> でないものやエンティティを選んでも、替えない。
/// 編集は、どれも Undo 1 回で戻る。できない操作は、何も変えずに偽を返す。
/// </summary>
[EditorPanel(PanelIds.AudioMixer, "Audio Mixer")]
public sealed partial class AudioMixerViewModel : ObservableObject, IDisposable
{
    private const string MixerExtension = ".mixer";

    private readonly AssetSelectionService? _selection;
    private readonly AssetDatabase? _database;
    private readonly OpenAssetDocuments? _documents;
    private readonly UndoStack? _undo;
    private readonly IRuntimeChannel? _channel;
    private readonly AudioMixerGroupUsage? _usage;
    private readonly IAudioMixerDeletePrompt? _prompt;
    private AssetGuid? _guid;
    private bool _isVisible;
    // ランタイムへ最後に送った購読の GUID。空は、購読していない。
    private string _subscribed = string.Empty;

    /// <summary>表示している Audio Mixer。無ければ null。</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasMixer))]
    private AudioMixerDocument? _document;

    [ObservableProperty]
    private bool _canRemoveSnapshot;

    /// <summary>パネルの登録が引数なしで作れるようにするための、何も出さない形。</summary>
    public AudioMixerViewModel()
    {
    }

    public AudioMixerViewModel(
        AssetSelectionService selection, AssetDatabase database, OpenAssetDocuments documents, UndoStack undo,
        IRuntimeChannel channel, AudioMixerGroupUsage usage, IAudioMixerDeletePrompt prompt)
    {
        _selection = selection;
        _database = database;
        _documents = documents;
        _undo = undo;
        _channel = channel;
        _usage = usage;
        _prompt = prompt;
        _selection.Changed += OnSelectionChanged;
        _documents.AudioMixerClosed += OnMixerClosed;
        _channel.Connected += OnConnected;
        _channel.Disconnected += ResetMeters;
        _channel.MessageReceived += OnMessageReceived;
        OnSelectionChanged(this, EventArgs.Empty);
    }

    public bool HasMixer => Document is not null;

    /// <summary>
    /// パネルが画面に見えているか。見えているあいだだけ、鳴っている大きさを購読する（見えていなければ、ランタイムは送らない）。
    /// 画面が開いたとき true、閉じたとき false にする。
    /// </summary>
    public bool IsVisible
    {
        get => _isVisible;
        set
        {
            if (SetProperty(ref _isVisible, value))
            {
                Subscribe(false);
            }
        }
    }

    public ObservableCollection<AudioMixerGroupViewModel> Groups { get; } = [];

    public ObservableCollection<AudioMixerSnapshotRow> Snapshots { get; } = [];

    public ObservableCollection<AudioMixerExposedRow> ExposedParameters { get; } = [];

    public void Dispose()
    {
        if (_selection is not null)
        {
            _selection.Changed -= OnSelectionChanged;
        }
        if (_documents is not null)
        {
            _documents.AudioMixerClosed -= OnMixerClosed;
        }
        if (_channel is not null)
        {
            _channel.Connected -= OnConnected;
            _channel.Disconnected -= ResetMeters;
            _channel.MessageReceived -= OnMessageReceived;
        }
        Show(null, null);
    }

    /// <summary>選んでいる Snapshot の音量を変える。</summary>
    public bool SetVolume(long group, float volume)
    {
        if (Document is not { } document || !float.IsFinite(volume))
        {
            return false;
        }
        var snapshot = document.Data.Snapshots.First(item => item.FileId == AudioMixerEdit.SelectedSnapshot(document.Data));
        // 鍵の無い 0 dB に 0 を入れても、鳴り方は変わらない。ファイルに鍵を足さない。
        if (snapshot.Volumes.GetValueOrDefault(group) == Math.Clamp(volume, AudioMixerSerializer.MinVolume, AudioMixerSerializer.MaxVolume))
        {
            return false;
        }
        return Apply("Set Volume", data => AudioMixerEdit.SetVolume(data, group, AudioMixerEdit.SelectedSnapshot(data), volume));
    }

    public bool SetMute(long group, bool isMuted)
    {
        return Apply("Set Mute", data => Unless(data, group, item => item.IsMuted == isMuted) ?? AudioMixerEdit.SetMute(data, group, isMuted));
    }

    public bool SetSolo(long group, bool isSolo)
    {
        return Apply("Set Solo", data => Unless(data, group, item => item.IsSolo == isSolo) ?? AudioMixerEdit.SetSolo(data, group, isSolo));
    }

    public bool SetBypass(long group, bool isBypassed)
    {
        return Apply(
            "Set Bypass", data => Unless(data, group, item => item.IsBypassed == isBypassed) ?? AudioMixerEdit.SetBypass(data, group, isBypassed));
    }

    /// <summary>親の子の終わりに、グループを足す。</summary>
    public bool AddGroup(long parent)
    {
        if (Document is not { } document)
        {
            return false;
        }
        // 番号と GUID は、ここで 1 回だけ作る。Redo でも同じものになる。
        var created = document.NewGroup();
        return Apply("Add Audio Mixer Group", data => AudioMixerEdit.AddGroup(data, parent, created));
    }

    /// <summary>
    /// グループと子孫を消す。使っていれば、先に数を出して確かめる。開いているシーンと Prefab の Output は、同じ 1 つの Undo で空にする。
    /// ほかのファイルは書き換えない。参照を数えられなかったときは、消さない。
    /// </summary>
    public bool RemoveGroup(long group)
    {
        if (Document is not { } document || document.Data.Groups.Count == 0 || document.Data.Groups[0].FileId == group
            || document.Data.Groups.FirstOrDefault(item => item.FileId == group) is not { } target)
        {
            return false;
        }
        var removed = AudioMixerEdit.Subtree(document.Data.Groups, group);
        IReadOnlyList<IUndoableCommand> outputs = [];
        // GUID の無い（.meta の無い）Audio Mixer は、どこからも指せない。
        if (_guid is { } guid)
        {
            if (_usage!.Count(guid, removed) is not { } count)
            {
                return false;
            }
            if ((count.Open > 0 || count.Closed > 0) && !_prompt!.Confirm(target.Name, count.Open, count.Closed))
            {
                return false;
            }
            outputs = _usage.ClearOpenOutputs(guid, removed);
        }
        var remove = AudioMixerCommands.Set(document, "Remove Audio Mixer Group", data => AudioMixerEdit.RemoveGroup(data, group));
        _undo!.Execute(outputs.Count == 0 ? remove : new CompositeCommand(remove.Name, [remove, .. outputs]));
        _usage!.DiscardStashedHistory();
        return true;
    }

    public bool RenameGroup(long group, string name)
    {
        return Apply("Rename Audio Mixer Group", data => AudioMixerEdit.RenameGroup(data, group, name));
    }

    public bool SetParent(long group, long parent)
    {
        return Apply("Move Audio Mixer Group", data => AudioMixerEdit.SetParent(data, group, parent));
    }

    /// <summary>親にできるか（自分と子孫、Master の移動は、できない）。ボタンとドラッグの可否に使う。</summary>
    public bool CanSetParent(long group, long parent)
    {
        return Changes(data => AudioMixerEdit.SetParent(data, group, parent));
    }

    /// <summary>選んでいる Snapshot の写しを足す。</summary>
    public bool AddSnapshot()
    {
        if (Document is not { } document)
        {
            return false;
        }
        var created = document.NewSnapshot();
        return Apply("Add Snapshot", data => AudioMixerEdit.AddSnapshot(data, created));
    }

    public bool RemoveSnapshot(long snapshot)
    {
        return Apply("Remove Snapshot", data => AudioMixerEdit.RemoveSnapshot(data, snapshot));
    }

    public bool RenameSnapshot(long snapshot, string name)
    {
        return Apply("Rename Snapshot", data => AudioMixerEdit.RenameSnapshot(data, snapshot, name));
    }

    /// <summary>そのあとの音量の編集が入る Snapshot を替える。</summary>
    public bool SelectSnapshot(long snapshot)
    {
        return Apply("Select Snapshot", data => AudioMixerEdit.SelectSnapshot(data, snapshot));
    }

    public bool SetStartSnapshot(long snapshot)
    {
        return Apply("Set Start Snapshot", data => AudioMixerEdit.SetStartSnapshot(data, snapshot));
    }

    public bool ExposeVolume(long group)
    {
        return Apply("Expose Volume", data => AudioMixerEdit.ExposeVolume(data, group));
    }

    /// <param name="index"><see cref="AudioMixerExposedRow.Index"/>。</param>
    public bool RenameExposed(int index, string name)
    {
        return Apply("Rename Exposed Parameter", data => AudioMixerEdit.RenameExposed(data, index, name));
    }

    /// <param name="index"><see cref="AudioMixerExposedRow.Index"/>。</param>
    public bool Unexpose(int index)
    {
        return Apply("Unexpose Parameter", data => AudioMixerEdit.Unexpose(data, index));
    }

    private static AudioMixerData? Unless(AudioMixerData data, long group, Func<AudioMixerGroupData, bool> isSame)
    {
        return data.Groups.FirstOrDefault(item => item.FileId == group) is { } found && isSame(found) ? data : null;
    }

    // 受け付けられない操作と、何も変わらない操作は、履歴に積まない。
    private bool Changes(Func<AudioMixerData, AudioMixerData> change)
    {
        if (Document is not { } document)
        {
            return false;
        }
        try
        {
            return change(document.Data) != document.Data;
        }
        catch (AudioMixerEditException)
        {
            return false;
        }
    }

    private bool Apply(string name, Func<AudioMixerData, AudioMixerData> change)
    {
        if (!Changes(change))
        {
            return false;
        }
        _undo!.Execute(AudioMixerCommands.Set(Document!, name, change));
        return true;
    }

    private void OnSelectionChanged(object? sender, EventArgs e)
    {
        // 選択が空になっても替えない。エンティティを選んだときも、アセットの選択は空になる。
        if (_selection!.Path is not { } path || !path.EndsWith(MixerExtension, StringComparison.OrdinalIgnoreCase))
        {
            return;
        }
        var fullPath = _database!.FullPath(path);
        if (_documents!.OpenAudioMixer(fullPath) is not { } document)
        {
            return;
        }
        var relative = AssetDatabase.Normalize(Path.GetRelativePath(_database.Root, fullPath));
        Show(document, _database.TryGetGuid(relative, out var guid) ? guid : null);
    }

    private void OnMixerClosed(AudioMixerDocument closed)
    {
        if (ReferenceEquals(closed, Document))
        {
            Show(null, null);
        }
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        Refresh();
    }

    private void Show(AudioMixerDocument? document, AssetGuid? guid)
    {
        if (ReferenceEquals(document, Document))
        {
            return;
        }
        if (Document is { } old)
        {
            old.Changed -= OnDocumentChanged;
        }
        Document = document;
        _guid = guid;
        if (document is not null)
        {
            document.Changed += OnDocumentChanged;
        }
        Refresh();
        ResetMeters();
        Subscribe(false);
    }

    private void Refresh()
    {
        var data = Document?.Data ?? new AudioMixerData();
        var selected = data.Snapshots.Count > 0 ? AudioMixerEdit.SelectedSnapshot(data) : 0;
        var current = data.Snapshots.FirstOrDefault(snapshot => snapshot.FileId == selected);
        var volumes = current?.Volumes;
        var effectValues = current?.EffectValues ?? new Dictionary<string, float>();
        var exposedGuids = data.ExposedParameters.Select(parameter => parameter.EffectParameterGuid).OfType<string>().ToHashSet();

        // 並びが同じなら、列を作り直さない（つまみの操作中に、画面の要素が入れ替わらないようにする）。
        if (!Groups.Select(group => group.FileId).SequenceEqual(data.Groups.Select(group => group.FileId)))
        {
            var old = Groups.ToDictionary(group => group.FileId);
            Groups.Clear();
            foreach (var group in data.Groups)
            {
                Groups.Add(old.GetValueOrDefault(group.FileId) ?? new AudioMixerGroupViewModel(this, group.FileId, group.Parent is null));
            }
        }
        var depths = new Dictionary<long, int>();
        for (var index = 0; index < data.Groups.Count; index++)
        {
            var group = data.Groups[index];
            var depth = group.Parent is { } parent ? depths.GetValueOrDefault(parent) + 1 : 0;
            depths[group.FileId] = depth;
            Groups[index].Update(
                group, depth, volumes?.GetValueOrDefault(group.FileId) ?? 0,
                data.ExposedParameters.All(parameter => parameter.Group != group.FileId));
            Groups[index].UpdateEffects(group, effectValues, exposedGuids);
        }

        Reset(Snapshots, data.Snapshots.Select(
            snapshot => new AudioMixerSnapshotRow(snapshot.FileId, snapshot.Name, snapshot.FileId == data.StartSnapshot, snapshot.FileId == selected)));
        var names = data.Groups.ToDictionary(group => group.FileId, group => group.Name);
        var targets = EffectTargets(data);
        // 音量でも、知っている加工の項目でもないものは、出さない（往復で残すだけ）。
        Reset(ExposedParameters, data.ExposedParameters
            .Select((parameter, index) => (parameter, index))
            .Where(item => item.parameter.Group is not null || item.parameter.EffectParameterGuid is not null)
            .Select(item => new AudioMixerExposedRow(
                item.index, item.parameter.Name,
                item.parameter.Group is { } owner
                    ? names.GetValueOrDefault(owner, string.Empty)
                    : targets.GetValueOrDefault(item.parameter.EffectParameterGuid!, string.Empty))));
        CanRemoveSnapshot = data.Snapshots.Count > 1;
    }

    private static void Reset<T>(ObservableCollection<T> target, IEnumerable<T> items)
    {
        var list = items.ToList();
        if (target.SequenceEqual(list))
        {
            return;
        }
        target.Clear();
        foreach (var item in list)
        {
            target.Add(item);
        }
    }
}
