using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Audio Mixer の編集の Undo のコマンド。1 回の変更が Undo 1 回。
/// <see cref="AudioMixerDocument"/> のメモリ上の値だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class AudioMixerCommands
{
    /// <summary>値を変える。<paramref name="change"/> は、今の値から新しい値を作る（<see cref="AudioMixerEdit"/> を使う）。</summary>
    public static IUndoableCommand Set(AudioMixerDocument document, string name, Func<AudioMixerData, AudioMixerData> change)
    {
        return new SetCommand(document, name, change);
    }

    /// <summary>中身を全部、読み直したものに入れ替える（外部の変更の取り込み）。</summary>
    internal static IUndoableCommand Replace(AudioMixerDocument document, AudioMixerDocument loaded)
    {
        return new ReplaceCommand(document, loaded);
    }

    [EditorCommand("AudioMixer.Replace")]
    private sealed class ReplaceCommand(AudioMixerDocument document, AudioMixerDocument loaded) : IUndoableCommand
    {
        private readonly AudioMixerData _data = document.Data;
        private readonly List<SceneYaml.Document> _source = document.Source;
        private readonly AudioMixerData _readData = document.ReadData;

        public string Name => "Reload Audio Mixer";

        public void Do()
        {
            document.Load(loaded.Data, loaded.Source, loaded.ReadData, 1);
        }

        public void Undo()
        {
            document.Load(_data, _source, _readData, -1);
        }
    }

    [EditorCommand("AudioMixer.Set")]
    private sealed class SetCommand(AudioMixerDocument document, string name, Func<AudioMixerData, AudioMixerData> change)
        : IUndoableCommand
    {
        private AudioMixerData? _before;
        private AudioMixerData? _after;
        // 読んだ木も組で覚える。このコマンドのあとの読み直しが履歴から捨てられると（Prefab Mode を閉じたとき）、
        // 値だけを戻しても、木は読み直したあとのまま残り、保存したファイルが壊れる。
        private List<SceneYaml.Document>? _source;
        private AudioMixerData? _readData;

        public string Name => name;

        public void Do()
        {
            _before ??= document.Data;
            _after ??= change(_before);
            _source ??= document.Source;
            _readData ??= document.ReadData;
            document.Load(_after, _source, _readData, 1);
        }

        public void Undo()
        {
            document.Load(_before!, _source!, _readData!, -1);
        }
    }
}
