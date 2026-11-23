namespace SDEngine.Editor.Core.Scene;

/// <summary>シーンのファイルの選択（ファイルの画面。WPF が実装し、テストは偽物を使う）。</summary>
public interface ISceneFileDialogs
{
    /// <summary>保存先を聞く（名前の無いシーンの Save、Save As）。取り消したときは null。</summary>
    /// <param name="currentPath">いまの保存先。無ければ null。</param>
    string? AskSavePath(string? currentPath);

    /// <summary>開くシーンのファイルを聞く（Open Scene）。取り消したときは null。</summary>
    string? AskOpenPath();
}

/// <summary>終了時などの保存確認の答え（Unity と同じ 3 つ）。</summary>
public enum UnsavedChoice
{
    Save,
    DontSave,
    Cancel,
}

/// <summary>未保存の変更があるときの確認の画面（Save、Don't Save、Cancel の 3 つ。WPF が実装し、テストは偽物を使う）。</summary>
public interface IUnsavedChangesPrompt
{
    /// <param name="sceneName">シーンの名前（未保存のシーンがあるときだけ。無ければ null）。</param>
    /// <param name="unsavedAssetNames">未保存のアセット（Profile、Material）の名前。</param>
    UnsavedChoice Ask(string? sceneName, IReadOnlyList<string> unsavedAssetNames);
}
