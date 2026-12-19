using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>
/// <c>RenderVerbs.Launcher</c> と <c>RenderVerbs.RuntimeDirectory</c> と <c>ScriptVerbs.BuilderFactory</c> は static。
/// 差し替えるテストのクラスを並列に走らせると、互いの差し替えを見てしまうため、このコレクションに入れて 1 つずつ走らせる。
/// </summary>
[CollectionDefinition(Name)]
public sealed class RenderLauncherCollection
{
    public const string Name = "RenderLauncher";
}
