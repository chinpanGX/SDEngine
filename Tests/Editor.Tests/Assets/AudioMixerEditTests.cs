using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

public sealed class AudioMixerEditTests
{
    public static TheoryData<string, Func<AudioMixerData, AudioMixerData>> BadEdits => new()
    {
        { "無い group", data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.MissingGroup, AudioMixerSamples.Snapshot, -6) },
        { "無い snapshot", data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.A, AudioMixerSamples.MissingSnapshot, -6) },
        { "NaN", data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.A, AudioMixerSamples.Snapshot, float.NaN) },
        { "正の無限大", data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.A, AudioMixerSamples.Snapshot, float.PositiveInfinity) },
        { "負の無限大", data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.A, AudioMixerSamples.Snapshot, float.NegativeInfinity) },
        { "Mute", data => AudioMixerEdit.SetMute(data, AudioMixerSamples.MissingGroup, true) },
        { "Solo", data => AudioMixerEdit.SetSolo(data, AudioMixerSamples.MissingGroup, true) },
        { "Bypass", data => AudioMixerEdit.SetBypass(data, AudioMixerSamples.MissingGroup, true) },
    };

    public static TheoryData<string, Func<AudioMixerData, AudioMixerData>, Func<AudioMixerData, object>> GoodEdits => new()
    {
        {
            "音量",
            data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.B, AudioMixerSamples.Quiet, -30),
            data => data.Snapshots[1].Volumes.GetValueOrDefault(AudioMixerSamples.B)
        },
        { "Mute", data => AudioMixerEdit.SetMute(data, AudioMixerSamples.B, true), data => data.Groups[4].IsMuted },
        { "Solo", data => AudioMixerEdit.SetSolo(data, AudioMixerSamples.B, true), data => data.Groups[4].IsSolo },
        { "Bypass", data => AudioMixerEdit.SetBypass(data, AudioMixerSamples.B, false), data => data.Groups[4].IsBypassed },
    };

    [Theory]
    [MemberData(nameof(BadEdits))]
    public void Edits_RefuseBadInput(string name, Func<AudioMixerData, AudioMixerData> change)
    {
        var document = AudioMixerSamples.Editor();
        var before = document.Data;
        var command = AudioMixerCommands.Set(document, name, change);

        Assert.Throws<AudioMixerEditException>(command.Do);

        Assert.Same(before, document.Data);
        Assert.False(document.IsDirty);
        Assert.Equal(AudioMixerSamples.EditorSample(), AudioMixerSerializer.Write(document));
    }

    [Theory]
    [MemberData(nameof(GoodEdits))]
    public void Edits_AreUndoneOnce(string name, Func<AudioMixerData, AudioMixerData> change, Func<AudioMixerData, object> read)
    {
        var document = AudioMixerSamples.Editor();
        var before = read(document.Data);
        var command = AudioMixerCommands.Set(document, name, change);

        command.Do();

        Assert.NotEqual(before, read(document.Data));
        Assert.True(document.IsDirty);

        command.Undo();

        Assert.Equal(before, read(document.Data));
        Assert.False(document.IsDirty);
        Assert.Equal(AudioMixerSamples.EditorSample(), AudioMixerSerializer.Write(document));
    }

    [Fact]
    public void Edits_DoNotChangeTheOldValue()
    {
        var data = AudioMixerSamples.Editor().Data;

        var muted = AudioMixerEdit.SetMute(data, AudioMixerSamples.B, true);
        var quiet = AudioMixerEdit.SetVolume(muted, AudioMixerSamples.B, AudioMixerSamples.Snapshot, -6);

        Assert.False(data.Groups[4].IsMuted);
        Assert.Equal(20, data.Snapshots[0].Volumes[AudioMixerSamples.B]);
        Assert.True(quiet.Groups[4].IsMuted);
        Assert.Equal(-6, quiet.Snapshots[0].Volumes[AudioMixerSamples.B]);
    }

    [Fact]
    public void StartSnapshot_IsChosen_AndUndoneOnce()
    {
        // 見本の m_TargetSnapshot は Quiet なので、変えていないことを見分けられるように、初めの Snapshot に替える。
        var text = AudioMixerSamples.EditorSample()
            .Replace("m_TargetSnapshot: {fileID: 24500020}", "m_TargetSnapshot: {fileID: 24500006}", StringComparison.Ordinal);
        var document = AudioMixerSerializer.Read(text, "editor_sample.mixer");
        var command = AudioMixerCommands.Set(
            document, "初めの Snapshot", data => AudioMixerEdit.SetStartSnapshot(data, AudioMixerSamples.Quiet));

        command.Do();

        var written = AudioMixerSerializer.Write(document);
        Assert.Contains("m_StartSnapshot: {fileID: 24500020}", written, StringComparison.Ordinal);
        Assert.Contains("m_TargetSnapshot: {fileID: 24500006}", written, StringComparison.Ordinal);

        command.Undo();

        Assert.Equal(text, AudioMixerSerializer.Write(document));
    }

    [Theory]
    [InlineData(AudioMixerSamples.MissingSnapshot)]
    [InlineData(AudioMixerSamples.Master)]
    public void StartSnapshot_RefusesAnUnknownSnapshot(long snapshot)
    {
        var data = AudioMixerSamples.Editor().Data;

        Assert.Throws<AudioMixerEditException>(() => AudioMixerEdit.SetStartSnapshot(data, snapshot));
    }

    public static TheoryData<string, Func<AudioMixerData, AudioMixerData>> RefusedTreeEdits => new()
    {
        { "Master を消す", data => AudioMixerEdit.RemoveGroup(data, AudioMixerSamples.Master) },
        { "Master を移す", data => AudioMixerEdit.SetParent(data, AudioMixerSamples.Master, AudioMixerSamples.B) },
        { "自分へ移す", data => AudioMixerEdit.SetParent(data, AudioMixerSamples.A, AudioMixerSamples.A) },
        { "子孫へ移す", data => AudioMixerEdit.SetParent(data, AudioMixerSamples.A, AudioMixerSamples.A1) },
        { "無い親", data => AudioMixerEdit.SetParent(data, AudioMixerSamples.A, AudioMixerSamples.MissingGroup) },
        { "空のグループ名", data => AudioMixerEdit.RenameGroup(data, AudioMixerSamples.A, string.Empty) },
        { "空の Snapshot 名", data => AudioMixerEdit.RenameSnapshot(data, AudioMixerSamples.Quiet, string.Empty) },
        { "同じ Snapshot 名", data => AudioMixerEdit.RenameSnapshot(data, AudioMixerSamples.Quiet, "Snapshot") },
        { "同じ音量の名前", data => AudioMixerEdit.RenameExposed(data, 0, "MasterVolume") },
        { "空の音量の名前", data => AudioMixerEdit.RenameExposed(data, 0, string.Empty) },
        { "範囲の外", data => AudioMixerEdit.UnexposeVolume(data, 2) },
        { "2 つ目の名前", data => AudioMixerEdit.ExposeVolume(data, AudioMixerSamples.A) },
        {
            "最後の Snapshot",
            data => AudioMixerEdit.RemoveSnapshot(AudioMixerEdit.RemoveSnapshot(data, AudioMixerSamples.Quiet), AudioMixerSamples.Snapshot)
        },
    };

    [Theory]
    [MemberData(nameof(RefusedTreeEdits))]
    public void TreeEdits_RefuseBadInput(string name, Func<AudioMixerData, AudioMixerData> change)
    {
        Assert.NotEmpty(name);
        Assert.Throws<AudioMixerEditException>(() => change(AudioMixerSamples.Editor().Data));
    }

    [Fact]
    public void TreeEdits_KeepTheDepthFirstOrder()
    {
        var data = AudioMixerSamples.Editor().Data;

        var moved = AudioMixerEdit.SetParent(data, AudioMixerSamples.A, AudioMixerSamples.B);
        Assert.Equal(["Master", "B", "A", "A1", "A2"], moved.Groups.Select(group => group.Name));
        Assert.Equal(AudioMixerSamples.B, moved.Groups[2].Parent);

        var created = new AudioMixerNewGroup(1, 2, "g", "v", "p", "e", "m");
        var added = AudioMixerEdit.AddGroup(data, AudioMixerSamples.A, created);
        Assert.Equal(["Master", "A", "A1", "A2", "New Group", "B"], added.Groups.Select(group => group.Name));
        Assert.All(added.Snapshots, snapshot => Assert.False(snapshot.Volumes.ContainsKey(1)));

        var removed = AudioMixerEdit.RemoveGroup(data, AudioMixerSamples.A);
        Assert.Equal(["Master", "B"], removed.Groups.Select(group => group.Name));
        Assert.Equal(["MasterVolume"], removed.ExposedParameters.Select(parameter => parameter.Name));
        Assert.All(removed.Snapshots, snapshot => Assert.DoesNotContain(AudioMixerSamples.A1, snapshot.Volumes.Keys));

        // 今と同じになる操作は、同じ値を返す（履歴を増やさないため）。
        Assert.Equal(data, AudioMixerEdit.SetParent(data, AudioMixerSamples.B, AudioMixerSamples.Master));
        Assert.Equal(data, AudioMixerEdit.RenameGroup(data, AudioMixerSamples.A, "A"));
        Assert.Equal(data, AudioMixerEdit.RenameSnapshot(data, AudioMixerSamples.Quiet, "Quiet"));
        Assert.Equal(data, AudioMixerEdit.RenameExposed(data, 0, "MusicVolume"));
    }

    [Fact]
    public void RemovingTheStartSnapshot_PicksTheFirst()
    {
        var data = AudioMixerSamples.Editor().Data;

        var withoutStart = AudioMixerEdit.RemoveSnapshot(data, AudioMixerSamples.Snapshot);
        Assert.Equal(AudioMixerSamples.Quiet, withoutStart.StartSnapshot);
        var withoutTarget = AudioMixerEdit.RemoveSnapshot(data, AudioMixerSamples.Quiet);
        Assert.Equal(AudioMixerSamples.Snapshot, withoutTarget.TargetSnapshot);
        Assert.Equal(AudioMixerSamples.Snapshot, AudioMixerEdit.SelectedSnapshot(withoutTarget));
    }
}
