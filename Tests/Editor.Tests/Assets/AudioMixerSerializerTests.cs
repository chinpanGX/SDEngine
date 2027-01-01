using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// C++ の AudioMixerFileTests と同じ見本（Tests/Data/AudioMixer）を使う。
internal static class AudioMixerSamples
{
    public const long Master = 24300002;
    public const long A = 24300010;
    public const long A1 = 24300012;
    public const long A2 = 24300014;
    public const long B = 24300016;
    public const long Snapshot = 24500006;
    public const long Quiet = 24500020;

    // どちらの見本にも無い番号。
    public const long MissingGroup = 24300999;
    public const long MissingSnapshot = 24500999;

    public static string EditorSample()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "AudioMixer", "editor_sample.mixer"));
    }

    public static string UnitySample()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "AudioMixer", "unity_sample.mixer"));
    }

    public static AudioMixerDocument Editor()
    {
        return AudioMixerSerializer.Read(EditorSample(), "editor_sample.mixer");
    }
}

public sealed class AudioMixerSerializerTests
{
    [Fact]
    public void RoundTrip_KeepsEveryValue_AndUnknownItems()
    {
        var editor = AudioMixerSamples.EditorSample();
        Assert.Equal(editor, AudioMixerSerializer.Write(AudioMixerSerializer.Read(editor)));

        // Unity は空の文字列を引用符なしで書く。その行も、読んだ形のまま書き戻す。
        var unity = AudioMixerSamples.UnitySample();
        Assert.Contains("  m_Name: \n", unity);
        Assert.Equal(unity, AudioMixerSerializer.Write(AudioMixerSerializer.Read(unity)));
    }

    [Fact]
    public void Read_EditorSample_HasTheTree()
    {
        var data = AudioMixerSamples.Editor().Data;

        Assert.Equal(["Master", "A", "A1", "A2", "B"], data.Groups.Select(group => group.Name));
        Assert.Equal(
            [null, AudioMixerSamples.Master, AudioMixerSamples.A, AudioMixerSamples.A, AudioMixerSamples.Master],
            data.Groups.Select(group => group.Parent));
        Assert.Equal([false, true, false, false, false], data.Groups.Select(group => group.IsMuted));
        Assert.Equal([false, false, true, false, false], data.Groups.Select(group => group.IsSolo));
        Assert.Equal([false, false, false, false, true], data.Groups.Select(group => group.IsBypassed));
        Assert.Equal(["Snapshot", "Quiet"], data.Snapshots.Select(snapshot => snapshot.Name));
        Assert.Equal(
            new Dictionary<long, float> { [AudioMixerSamples.A] = -6, [AudioMixerSamples.A1] = -80, [AudioMixerSamples.B] = 20 },
            data.Snapshots[0].Volumes);
        Assert.Equal(
            new Dictionary<long, float> { [AudioMixerSamples.Master] = -20, [AudioMixerSamples.A] = -12.5f, [AudioMixerSamples.A2] = 3 },
            data.Snapshots[1].Volumes);
        Assert.Equal(AudioMixerSamples.Snapshot, data.StartSnapshot);
        Assert.Equal(AudioMixerSamples.Quiet, data.TargetSnapshot);
        Assert.Equal(["MusicVolume", "MasterVolume"], data.ExposedParameters.Select(parameter => parameter.Name));
        Assert.Equal([AudioMixerSamples.A, AudioMixerSamples.Master], data.ExposedParameters.Select(parameter => parameter.Group));
    }

    [Fact]
    public void Read_UnitySample_SkipsWhatIsNotAVolume()
    {
        var data = AudioMixerSerializer.Read(AudioMixerSamples.UnitySample()).Data;

        // どこからも指されないグループは使わない。
        Assert.Equal(["Master", "A", "A1", "B"], data.Groups.Select(group => group.Name));
        Assert.Equal(3, data.Snapshots[0].Volumes.Count);
        Assert.Equal([24300010L, null], data.ExposedParameters.Select(parameter => parameter.Group));
    }

    [Fact]
    public void RoundTrip_KeepsEditedValues()
    {
        var document = AudioMixerSamples.Editor();
        var data = document.Data;
        var edited = data with
        {
            Groups = data.Groups
                .Select(group => group with
                {
                    Name = group.Name + " 2",
                    IsMuted = !group.IsMuted,
                    IsSolo = !group.IsSolo,
                    IsBypassed = !group.IsBypassed,
                })
                .ToList(),
            Snapshots = data.Snapshots
                .Select(snapshot => snapshot with
                {
                    Name = snapshot.Name + " 2",
                    Volumes = data.Groups.ToDictionary(group => group.FileId, group => (float)(group.FileId % 7) - 3.5f),
                })
                .ToList(),
            StartSnapshot = AudioMixerSamples.Quiet,
            TargetSnapshot = AudioMixerSamples.Snapshot,
            ExposedParameters =
            [
                data.ExposedParameters[1] with { Name = "Renamed" },
                new AudioMixerExposedParameter { Name = "Added", Group = AudioMixerSamples.B },
            ],
        };
        document.Apply(edited, 1);

        var yaml = AudioMixerSerializer.Write(document);
        var read = AudioMixerSerializer.Read(yaml).Data;

        Assert.Equal(edited.Groups, read.Groups);
        Assert.Equal(edited.Snapshots.Select(snapshot => snapshot.Name), read.Snapshots.Select(snapshot => snapshot.Name));
        for (var index = 0; index < edited.Snapshots.Count; index++)
        {
            Assert.Equal(edited.Snapshots[index].Volumes, read.Snapshots[index].Volumes);
        }
        Assert.Equal(edited.StartSnapshot, read.StartSnapshot);
        Assert.Equal(edited.TargetSnapshot, read.TargetSnapshot);
        Assert.Equal(["Renamed", "Added"], read.ExposedParameters.Select(parameter => parameter.Name));
        Assert.Equal([AudioMixerSamples.Master, AudioMixerSamples.B], read.ExposedParameters.Select(parameter => parameter.Group));
        // Mute は Snapshot ではなく、グループのドキュメントに書く。
        Assert.DoesNotContain("m_Mute", SnapshotText(yaml));
    }

    [Fact]
    public void ReadGroups_ListsGroupsInTreeOrder()
    {
        var groups = AudioMixerSerializer.ReadGroups(AudioMixerSamples.EditorSample());

        Assert.Equal(
            [
                new MetaSubAsset("AudioMixerGroup", "Master", AudioMixerSamples.Master),
                new MetaSubAsset("AudioMixerGroup", "A", AudioMixerSamples.A),
                new MetaSubAsset("AudioMixerGroup", "A1", AudioMixerSamples.A1),
                new MetaSubAsset("AudioMixerGroup", "A2", AudioMixerSamples.A2),
                new MetaSubAsset("AudioMixerGroup", "B", AudioMixerSamples.B),
            ],
            groups);
    }

    [Theory]
    [InlineData("--- !u!241 &24100000\nAudioMixerController:", "--- !u!999 &24100000\nAudioMixerController:")]
    [InlineData("m_MasterGroup: {fileID: 24300002}", "m_MasterGroup: {fileID: 24300999}")]
    [InlineData("  m_Snapshots:\n  - {fileID: 24500006}\n  - {fileID: 24500020}\n", "  m_Snapshots: []\n")]
    [InlineData("b0000000000000000000000000000002: -6", "b0000000000000000000000000000002: loud")]
    [InlineData("m_Mute: 1", "m_Mute: yes")]
    [InlineData("  m_Children: []\n", "  m_Children: 3\n")]
    public void Read_RefusesBrokenFiles(string from, string to)
    {
        var yaml = AudioMixerSamples.EditorSample();
        Assert.Contains(from, yaml);

        Assert.Throws<AudioMixerException>(() => AudioMixerSerializer.Read(yaml.Replace(from, to, StringComparison.Ordinal)));
    }

    [Fact]
    public void Read_DropsChildrenThatAreMissingSharedOrLooped()
    {
        var yaml = AudioMixerSamples.EditorSample()
            // A2 の子に、無いグループ、A1（2 つ目の親）、Master（輪）を足す。
            .Replace(
                "  m_Name: A2\n  m_AudioMixer: {fileID: 24100000}\n  m_GroupID: a0000000000000000000000000000004\n  m_Children: []\n",
                "  m_Name: A2\n  m_AudioMixer: {fileID: 24100000}\n  m_GroupID: a0000000000000000000000000000004\n  m_Children:\n"
                + "  - {fileID: 24300999}\n  - {fileID: 24300012}\n  - {fileID: 24300002}\n",
                StringComparison.Ordinal);

        var document = AudioMixerSerializer.Read(yaml);

        Assert.Equal(["Master", "A", "A1", "A2", "B"], document.Data.Groups.Select(group => group.Name));
        Assert.Equal(AudioMixerSamples.A, document.Data.Groups[2].Parent);
        // 外した子も、往復で残す。
        Assert.Equal(yaml, AudioMixerSerializer.Write(document));
    }

    [Fact]
    public void Volume_IsClamped()
    {
        var document = AudioMixerSamples.Editor();
        var before = document.Data.Snapshots[0].Volumes;

        var loud = AudioMixerEdit.SetVolume(document.Data, AudioMixerSamples.A, AudioMixerSamples.Quiet, 30);
        var silent = AudioMixerEdit.SetVolume(document.Data, AudioMixerSamples.A, AudioMixerSamples.Quiet, -100);

        Assert.Equal(20, loud.Snapshots[1].Volumes[AudioMixerSamples.A]);
        Assert.Equal(-80, silent.Snapshots[1].Volumes[AudioMixerSamples.A]);
        Assert.Equal(before, loud.Snapshots[0].Volumes);
        Assert.Equal(before, silent.Snapshots[0].Volumes);

        // ファイルに書いてある範囲の外の値も、読むときに収める。
        var yaml = AudioMixerSamples.EditorSample()
            .Replace("b0000000000000000000000000000002: -12.5", "b0000000000000000000000000000002: 30", StringComparison.Ordinal)
            .Replace("b0000000000000000000000000000004: 3", "b0000000000000000000000000000004: -100", StringComparison.Ordinal);
        var read = AudioMixerSerializer.Read(yaml).Data.Snapshots[1].Volumes;
        Assert.Equal(20, read[AudioMixerSamples.A]);
        Assert.Equal(-80, read[AudioMixerSamples.A2]);
    }

    private static string SnapshotText(string yaml)
    {
        return yaml[yaml.IndexOf("--- !u!245", StringComparison.Ordinal)..];
    }

    private static void Do(AudioMixerDocument document, Func<AudioMixerData, AudioMixerData> change)
    {
        AudioMixerCommands.Set(document, "test", change).Do();
    }

    [Fact]
    public void AddedGroupAndSnapshot_SurviveSaveAndReload()
    {
        var document = AudioMixerSamples.Editor();
        var first = document.NewGroup();
        Do(document, data => AudioMixerEdit.AddGroup(data, AudioMixerSamples.Master, first));
        var second = document.NewGroup();
        Do(document, data => AudioMixerEdit.AddGroup(data, first.FileId, second));
        Do(document, data => AudioMixerEdit.SetVolume(data, first.FileId, AudioMixerEdit.SelectedSnapshot(data), -6));
        var snapshot = document.NewSnapshot();
        Do(document, data => AudioMixerEdit.AddSnapshot(data, snapshot));

        var text = AudioMixerSerializer.Write(document);
        Assert.Equal(text, AudioMixerSerializer.Write(document));

        var read = AudioMixerSerializer.Read(text).Data;
        Assert.Equal(["Master", "A", "A1", "A2", "B", "New Group", "New Group"], read.Groups.Select(group => group.Name));
        Assert.Equal([AudioMixerSamples.Master, first.FileId], read.Groups.Skip(5).Select(group => group.Parent));
        Assert.Equal([first.FileId, second.FileId], read.Groups.Skip(5).Select(group => group.FileId));
        Assert.Equal(["Snapshot", "Quiet", "New Snapshot"], read.Snapshots.Select(item => item.Name));
        Assert.False(read.Snapshots[0].Volumes.ContainsKey(first.FileId));
        Assert.Equal(-6, read.Snapshots[1].Volumes[first.FileId]);
        Assert.Equal(-6, read.Snapshots[2].Volumes[first.FileId]);
        Assert.Equal(-20, read.Snapshots[2].Volumes[AudioMixerSamples.Master]);
        Assert.Equal(snapshot.FileId, read.Snapshots[2].FileId);

        foreach (var created in new[] { first, second })
        {
            Assert.Contains($"--- !u!243 &{created.FileId}\n", text);
            Assert.Contains($"--- !u!244 &{created.AttenuationFileId}\n", text);
            Assert.Contains($"  m_Effects:\n  - {{fileID: {created.AttenuationFileId}}}\n", text);
            Assert.Contains($"  m_EffectID: {created.EffectGuid}\n  m_EffectName: Attenuation\n  m_MixLevel: {created.MixLevelGuid}\n", text);
        }
        long[] ids = [first.FileId, first.AttenuationFileId, second.FileId, second.AttenuationFileId, snapshot.FileId];
        Assert.Equal(ids.Length, ids.Distinct().Count());
        Assert.DoesNotContain(0, ids);
        Assert.DoesNotContain(ids, id => text.Split($"&{id}\n").Length != 2);
        string[] guids =
        [
            first.GroupGuid, first.VolumeGuid, first.PitchGuid, first.EffectGuid, first.MixLevelGuid,
            second.GroupGuid, second.VolumeGuid, second.PitchGuid, second.EffectGuid, second.MixLevelGuid, snapshot.SnapshotGuid,
        ];
        Assert.Equal(guids.Length, guids.Distinct().Count());
        Assert.All(guids, guid => Assert.Matches("^[0-9a-f]{32}$", guid));
        Assert.DoesNotContain(new string('0', 32), guids);
    }

    [Fact]
    public void AddedSnapshot_CopiesPitchAndEffectValues()
    {
        const string volume = "    b0000000000000000000000000000004: 3\n";
        const string pitch = "    c0000000000000000000000000000001: 1.5\n";
        var document = AudioMixerSerializer.Read(AudioMixerSamples.EditorSample().Replace(volume, volume + pitch));
        var first = document.NewSnapshot();
        Do(document, data => AudioMixerEdit.AddSnapshot(data, first));
        Do(document, data => AudioMixerEdit.SelectSnapshot(data, first.FileId));
        var second = document.NewSnapshot();
        Do(document, data => AudioMixerEdit.AddSnapshot(data, second));
        Do(document, data => AudioMixerEdit.RemoveSnapshot(data, first.FileId));

        var text = AudioMixerSerializer.Write(document);
        Assert.DoesNotContain(first.FileId.ToString(), text);
        var copy = text[text.IndexOf($"&{second.FileId}\n", StringComparison.Ordinal)..];
        copy = copy[..(copy.IndexOf("\n--- ", StringComparison.Ordinal) is var end and >= 0 ? end : copy.Length)];
        Assert.Contains(pitch, copy);
        Assert.Contains($"  m_SnapshotID: {second.SnapshotGuid}\n", copy);
        Assert.NotEqual("f0000000000000000000000000000002", second.SnapshotGuid);
        Assert.Equal(["Snapshot", "Quiet", "New Snapshot 1"], AudioMixerSerializer.Read(text).Data.Snapshots.Select(item => item.Name));
    }

    [Fact]
    public void RemovedGroup_LeavesNoDocuments()
    {
        const string exposed = "    name: MasterVolume\n";
        const string value = "    b0000000000000000000000000000002: -6\n";
        const string effect = "  - {fileID: 24400011}\n";
        var yaml = AudioMixerSamples.EditorSample()
            .Replace(exposed, exposed + "  - guid: c0000000000000000000000000000002\n    name: APitch\n")
            .Replace(value, value + "    c0000000000000000000000000000002: 2\n")
            .Replace(effect, effect + "  - {fileID: 24400099}\n")
            + "--- !u!244 &24400099\nAudioMixerEffectController:\n  m_EffectID: d0000000000000000000000000000099\n"
            + "  m_EffectName: Lowpass\n  m_MixLevel: e0000000000000000000000000000099\n"
            + "--- !u!243 &24300098\nAudioMixerGroupController:\n  m_Name: Orphan\n  m_Volume: b0000000000000000000000000000098\n";
        var document = AudioMixerSerializer.Read(yaml);
        var before = AudioMixerSerializer.Write(document);
        var command = AudioMixerCommands.Set(document, "test", data => AudioMixerEdit.RemoveGroup(data, AudioMixerSamples.A));
        command.Do();

        var text = AudioMixerSerializer.Write(document);
        string[] gone =
        [
            "24300010", "24300012", "24300014", "24400011", "24400013", "24400015", "24400099",
            "b0000000000000000000000000000002", "b0000000000000000000000000000003", "b0000000000000000000000000000004",
            "c0000000000000000000000000000002", "MusicVolume", "APitch",
        ];
        Assert.All(gone, item => Assert.DoesNotContain(item, text));
        Assert.Contains("--- !u!243 &24300098\n", text);
        Assert.Contains("name: MasterVolume\n", text);
        var read = AudioMixerSerializer.Read(text).Data;
        Assert.Equal(["Master", "B"], read.Groups.Select(group => group.Name));
        Assert.Equal(20, read.Snapshots[0].Volumes[AudioMixerSamples.B]);

        command.Undo();
        Assert.Equal(before, AudioMixerSerializer.Write(document));
    }
}
