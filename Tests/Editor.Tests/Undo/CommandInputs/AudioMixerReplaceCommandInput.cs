using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("AudioMixer.Replace")]
internal sealed class AudioMixerReplaceCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = AudioMixerSamples.Editor();
        var loaded = AudioMixerSamples.Editor();
        AudioMixerCommands.Set(loaded, "Remove Group", data => AudioMixerEdit.RemoveGroup(data, AudioMixerSamples.A)).Do();
        return new CommandCase(
            () => EditorStateDigest.AudioMixer(document),
            () => CommandCase.Execute(AudioMixerCommands.Replace(document, AudioMixerSerializer.Read(AudioMixerSerializer.Write(loaded)))));
    }
}
