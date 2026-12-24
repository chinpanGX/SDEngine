namespace SDEngine.Editor.Core.Hub;

/// <summary>フォルダを選ぶ画面。</summary>
public interface IFolderPicker
{
    /// <summary>選んだフォルダの絶対パス。取り消したときは null。</summary>
    string? Pick();
}
