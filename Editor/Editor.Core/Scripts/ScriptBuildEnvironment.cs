namespace SDEngine.Editor.Core.Scripts;

/// <summary>スクリプトのビルドの構成。エンジンの DLL と同じものにする（C ランタイムの版が合わないと動かない）。</summary>
public enum ScriptBuildConfiguration
{
    Debug,
    Release,
}

/// <summary>
/// スクリプトのビルドに渡す、エンジンの側の入力。
/// 場所は開発のツリーと配るエディタの一式で違うので、ここでは探さず、呼ぶ側が渡す。
/// </summary>
/// <param name="IncludeDirectories">エンジンのヘッダのフォルダ。</param>
/// <param name="EngineLibrary">エンジンの DLL のインポートライブラリ（<c>SDEngine.lib</c>）のフルパス。</param>
/// <param name="Configuration">エンジンと同じ構成。</param>
public sealed record ScriptBuildEnvironment(
    IReadOnlyList<string> IncludeDirectories,
    string EngineLibrary,
    ScriptBuildConfiguration Configuration);
