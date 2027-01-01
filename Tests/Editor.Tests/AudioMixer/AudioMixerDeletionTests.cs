using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

/// <summary>Project でファイルを消したときの、Audio Mixer のパネル。</summary>
public sealed class AudioMixerDeletionTests
{
    private const string PathA = "Assets/Audio/A.mixer";
    private const string PathB = "Assets/B.mixer";

    [Fact]
    public void DeletingTheShownMixer_ClearsThePanel()
    {
        // (a) A を選んだまま、A を消す。
        using (var rig = new DeletionRig())
        {
            Assert.True(rig.Deleter.Delete([PathA]));
            rig.AssertCleared();
        }
        // (b) 別のアセットを選んでから、フォルダごと消す。
        using (var rig = new DeletionRig())
        {
            rig.Mixer.Context.AssetSelection.Select("Assets/M.mat");
            Assert.True(rig.Deleter.Delete(["Assets/Audio"]));
            rig.AssertCleared();
        }
        // (c) エンティティを選ぶと、アセットの選択が空になる。
        using (var rig = new DeletionRig())
        {
            rig.Mixer.Context.AssetSelection.Clear();
            rig.AssertStillShowsA();
        }
        // (d) 表示していない文書が閉じる。
        using (var rig = new DeletionRig())
        {
            Assert.True(rig.Deleter.Delete([PathB]));
            rig.AssertStillShowsA();
        }
    }

    /// <summary>B、A の順に選び、A の音量を変えた形。削除は、本番と同じにつなぐ。</summary>
    private sealed class DeletionRig : IDisposable
    {
        private readonly FolderRecycleBin _bin = new();
        private readonly InspectorViewModel _inspector;
        private readonly int _sentBefore;
        private readonly AudioMixerDocument _documentA;

        public DeletionRig()
        {
            var context = Mixer.Context;
            context.Files.Write(PathA, AudioMixerSamples.EditorSample());
            context.Files.Write(PathB, AudioMixerSamples.EditorSample());
            context.Files.Write("Assets/M.mat");
            context.Files.Database.Refresh();
            _inspector = new InspectorViewModel(
                context.Scene, context.Selection, context.Undo, PrefabTestContext.Schema, assetSelection: context.AssetSelection);
            Deleter = new AssetDeleter(
                context.Files.Database, _bin, new YesPrompt(), context.Scene, null, new MaterialStore(context.Files.Root, Mixer.Tracker),
                new VolumeProfileStore(PrefabTestContext.Schema, context.Files.Root, Mixer.Tracker, context.Files.Database),
                context.AssetSelection, new LogStore());
            AssetDeletion.Connect(
                new ProjectViewModel(), Deleter, context.Files.Database, Mixer.Documents, _inspector, context.Hierarchy);
            Mixer.Model.IsVisible = true;
            context.AssetSelection.Select(PathB);
            context.AssetSelection.Select(PathA);
            Assert.True(Mixer.Model.SetVolume(AudioMixerSamples.A, -12));
            _documentA = Mixer.Model.Document!;
            Assert.True(Mixer.Tracker.HasDirty);
            _sentBefore = Subscriptions().Count;
        }

        public AudioMixerRig Mixer { get; } = new();

        public AssetDeleter Deleter { get; }

        public void AssertCleared()
        {
            Assert.False(Mixer.Model.HasMixer);
            Assert.Null(Mixer.Model.Document);
            Assert.Empty(Mixer.Model.Groups);
            Assert.Equal(string.Empty, Subscriptions()[^1]);
            Assert.Equal(_sentBefore + 1, Subscriptions().Count);
            Assert.False(Mixer.Tracker.HasDirty);
            Mixer.Tracker.SaveAll();
            Assert.False(Mixer.Context.Files.Exists(PathA));
        }

        public void AssertStillShowsA()
        {
            Assert.Same(_documentA, Mixer.Model.Document);
            Assert.NotEmpty(Mixer.Model.Groups);
            Assert.Equal(_sentBefore, Subscriptions().Count);
        }

        public void Dispose()
        {
            _inspector.Dispose();
            Mixer.Dispose();
            _bin.Dispose();
        }

        private List<string> Subscriptions()
        {
            return Mixer.Channel.SentEnvelopes.Where(envelope => envelope.Type == SubscribeAudioMeters.MessageType)
                .Select(envelope => envelope.ReadBody<SubscribeAudioMeters>().Guid).ToList();
        }
    }

    private sealed class YesPrompt : IAssetDeletePrompt
    {
        public bool Confirm(IReadOnlyList<string> paths) => true;
    }
}
