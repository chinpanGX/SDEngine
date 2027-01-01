using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Add Component の Physics の分類に、物理のコンポーネントが出る（本物の Editor.exe）。
public class PhysicsComponentsTests
{
    private const string ItemPrefix = "AddComponent_Item_";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    [DesktopFact]
    public void AddComponentListsFourPhysicsComponents()
    {
        using var app = EditorApp.Launch(testScene: "Tests/Scenes/inspector_basic.scene", select: "Cube");

        // 項目のボタンは 1 つずつ行の要素に入っていて、その親が一覧。
        var rigidbody = OpenPhysicsCategory(app);
        var items = rigidbody.Parent.Parent.FindAllDescendants()
            .Select(item => item.Properties.AutomationId.ValueOrDefault ?? "")
            .Where(id => id.StartsWith(ItemPrefix, StringComparison.Ordinal))
            .Select(id => id[ItemPrefix.Length..])
            .Order(StringComparer.Ordinal)
            .ToList();

        Assert.Equal(
            [
                "BoxCollider", "CapsuleCollider", "CharacterController", "CharacterWalk", "MeshCollider", "Rigidbody",
                "SphereCollider",
            ],
            items);
        // ポップアップが開いたままだと、窓への Close が効かない。Esc では閉じないので、項目を選んで閉じる。
        rigidbody.Patterns.Invoke.Pattern.Invoke();
        app.CloseNormally();
    }

    // 窓が前面でないとポップアップが閉じることがあるので、項目が見つかるまでボタンを押し直す。
    private static AutomationElement OpenPhysicsCategory(EditorApp app)
    {
        var button = app.WaitForElementAnywhere("Inspector_AddComponent", s_wait);
        Assert.NotNull(button);
        var deadline = DateTime.UtcNow + s_wait;
        while (DateTime.UtcNow < deadline)
        {
            button.Patterns.Invoke.Pattern.Invoke();
            var category = app.WaitForElementAnywhere("AddComponent_Category_Physics", TimeSpan.FromSeconds(2));
            if (category is null)
            {
                continue;
            }
            category.Patterns.Invoke.Pattern.Invoke();
            if (app.WaitForElementAnywhere(ItemPrefix + "Rigidbody", TimeSpan.FromSeconds(2)) is { } item)
            {
                return item;
            }
        }
        throw new TimeoutException("Add Component の Physics の分類に Rigidbody が無い");
    }
}
