// Items, inventories and equipment (mirrors tests/c/test_c_items.c).
using Xunit;

namespace Mge.Tests;

public class ItemTests
{
    private const string Data = """
        {"format": "mge-items", "version": 1, "items": {
            "potion": {"title": "Healing potion", "maxStack": 5, "weight": 0.5,
                       "use": {"effects": ["mending"]}, "data": {"price": 3}},
            "sword": {"tags": ["weapon.sword"], "weight": 3,
                      "equip": {"modifiers": [{"attribute": "power", "value": 5}]}}}}
        """;

    private sealed class Shop : Game
    {
        public readonly List<(ItemEventKind, string, int)> Seen = new();
        public bool Done;

        public override bool Init(App app)
        {
            Entity hero = app.CreateEntity(), chest = app.CreateEntity();
            Attributes.Define(app, hero, new AttributeDesc("health", 50));
            Attributes.Define(app, hero, new AttributeDesc("power", 10));
            Assert.Throws<MgeException>(() =>
                Items.Add(app, """{"format": "mge-items", "items": {"x": {"stack": 1}}}"""));
            Assert.Throws<MgeException>(() => Items.Load(app, "there/is/no/such.items.json"));
            string path = Path.Combine(Path.GetTempPath(), "mge_cs_515.items.json");
            File.WriteAllText(path, Data);
            Items.Load(app, path);
            File.Delete(path);
            Abilities.Add(app, """
                {"format": "mge-abilities", "effects": {"mending": {"changes": [{"attribute": "health", "by": 10}]}}}
                """);
            Assert.Equal(new ItemInfo("Healing potion", "", 5, 0.5f, """{"price":3}"""), Items.Info(app, "potion"));
            Assert.Null(Items.Info(app, "unicorn"));

            Assert.Equal(0, Inventory.AddSlots(app, hero, 4));
            Assert.Equal(4, Inventory.AddEquipment(app, hero, "hand", "weapon"));
            Assert.Equal(0, Inventory.AddSlots(app, chest, 1));
            Assert.Throws<MgeException>(() => Inventory.AddSlots(app, chest, 0));
            Assert.Equal(4, Inventory.Find(app, hero, "hand"));
            Assert.Null(Inventory.Find(app, hero, "head"));

            Assert.Equal(7, Inventory.Give(app, hero, "potion", 7));
            Assert.Equal((7, 13), (Inventory.Count(app, hero, "potion"), Inventory.Room(app, hero, "potion")));
            Assert.Equal(3, Inventory.Move(app, hero, 0, chest, 0, 3));
            Assert.Equal(3, Inventory.Move(app, chest, 0, hero, 1));
            Assert.Equal(2, Inventory.Split(app, hero, 1, 1));
            Assert.Null(Inventory.Split(app, hero, 1, 100));
            Assert.Equal(1, Inventory.Discard(app, hero, 2));
            Assert.Equal(6, Inventory.Take(app, hero, "potion", 100));
            Assert.Equal(1, Inventory.Give(app, hero, "potion"));

            Assert.NotNull(Items.OnEvent(app, e => Seen.Add((e.Kind, e.Item, e.Slot))));
            Assert.Equal(1, Inventory.Give(app, hero, "sword"));
            Assert.Equal(4, Inventory.Equip(app, hero, 1));
            Assert.Equal(15, Attributes.Value(app, hero, "power"));
            Assert.Equal(3.5f, Inventory.Weight(app, hero));
            Assert.Equal(5, Inventory.Slots(app, hero).Length);
            Assert.Equal(new InventorySlot("sword", 1, null, "hand", "weapon", true), Inventory.Slot(app, hero, 4));
            Assert.Null(Inventory.Slot(app, hero, 5));
            Assert.Equal(1, Inventory.Unequip(app, hero, 4));
            Assert.Equal(10, Attributes.Value(app, hero, "power"));

            Assert.True(Inventory.Use(app, hero, 0));
            Assert.False(Inventory.Use(app, hero, 1));
            Assert.Equal(60, Attributes.Value(app, hero, "health"));
            Inventory.Sort(app, hero);
            Assert.True(Inventory.GiveInstance(app, hero, "sword", chest));
            Assert.Equal(chest, Inventory.Slot(app, hero, 1)!.Value.Instance);
            return Done = true;
        }
    }

    [Fact]
    public void InventoriesAndEquipment()
    {
        var shop = new Shop();
        App.Run(new Config { Headless = true, MaxFrames = 3 }, shop);
        Assert.True(shop.Done);
        var swords = shop.Seen.Where(e => e.Item2 == "sword").Take(2);
        Assert.Equal(new[] { (ItemEventKind.Added, "sword", 1), (ItemEventKind.Equipped, "sword", 4) }, swords);
        Assert.Contains((ItemEventKind.Used, "potion", 0), shop.Seen);
        Assert.Contains((ItemEventKind.Unequipped, "sword", 4), shop.Seen);
    }
}
