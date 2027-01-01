using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("AudioMixer.Set")]
internal sealed class AudioMixerCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = AudioMixerSamples.Editor();
        return new CommandCase(
            () => EditorStateDigest.AudioMixer(document),
            () => CommandCase.Execute(AudioMixerCommands.Set(
                document, "Set Volume", data => AudioMixerEdit.SetVolume(data, AudioMixerSamples.B, AudioMixerSamples.Quiet, -30))));
    }
}
