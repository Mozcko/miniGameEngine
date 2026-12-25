// Items, inventories and equipment (#515). What items are is data: JSON with "format": "mge-items"
// (docs/schemas/items.schema.json, checked by `mge validate`). An inventory is a list of slots; those of equipment put
// the modifiers of their item on the entity's Attributes. Heroes, chests and shops are entities with one.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>What the data says about an item. Title: for the player. Data: the "data" that the game wrote in the file, as
/// JSON; "null" if it has none.</summary>
public readonly record struct ItemInfo(string Title, string Description, int MaxStack, float Weight, string Data);

/// <summary>Item: "" = empty. Instance: of one that isn't like the others (Inventory.GiveInstance). Name: of an equipment
/// slot. Accepts: the tag that its item must have, "" = anything.</summary>
public readonly record struct InventorySlot(string Item, int Count, Entity? Instance, string Name, string Accepts,
    bool Equips);

public enum ItemEventKind
{
    /// <summary>Also from another inventory.</summary>
    Added = 0,
    Removed = 1,
    Equipped = 2,
    Unequipped = 3,
    Used = 4,
}

/// <summary>Slot: where it is, or was; the first one of several.</summary>
public readonly record struct ItemEvent(ItemEventKind Kind, Entity Entity, string Item, int Count, int Slot,
    Entity? Instance);

internal sealed record ItemCallback(Action<ItemEvent> Handler);

/// <summary>What there is.</summary>
public static unsafe class Items
{
    /// <summary>The file takes the place of the one before. Loading it again while the game runs changes the equipment that
    /// is on, too. With mistakes in it nothing changes, and the exception says where they are.</summary>
    public static void Load(App app, string path) => App.Check(Native.ItemsLoad(app.Raw, path));
    /// <summary>The same from a string, on top of the file: items of the same name replace those.</summary>
    public static void Add(App app, string json) => App.Check(Native.ItemsAdd(app.Raw, json));

    /// <summary>What the data says about it, or null.</summary>
    public static ItemInfo? Info(App app, string item)
    {
        var r = new NativeItemInfo { StructSize = (nuint)sizeof(NativeItemInfo) };
        if (Native.ItemGetInfo(app.Raw, item, &r) != 0) return null;
        return new ItemInfo(Text(r.Title), Text(r.Description), r.MaxStack, r.Weight, Text(r.Data));
    }

    /// <summary>Calls handler after Update for each event, until App.Unsubscribe or the app ends.</summary>
    public static Subscription? OnEvent(App app, Action<ItemEvent> handler)
    {
        int key = AppCallbacksStore.Add(new ItemCallback(handler));
        ulong sub = Native.ItemsOnEvent(app.Raw, &Happened, key);
        if (sub == 0)
        {
            AppCallbacksStore.Remove(key);
            return null;
        }
        AppCallbacksStore.TrackSubscription(sub, key);
        return new Subscription(sub);
    }

    [UnmanagedCallersOnly]
    private static void Happened(NativeItemEvent* e, nint user)
    {
        if (AppCallbacksStore.Get((int)user) is not ItemCallback c) return;
        var happened = new ItemEvent((ItemEventKind)e->Kind, new Entity(e->Entity), Text(e->Item), e->Count, e->Slot,
            Maybe(e->Instance));
        AppCallbacksStore.Guard(() => c.Handler(happened));
    }

    internal static Entity? Maybe(ulong entity) => entity == Entity.Null.Value ? null : new Entity(entity);
    internal static string Text(byte* text) => Marshal.PtrToStringUTF8((nint)text) ?? "";
}

/// <summary>What entities have and wear. Slots and entities that don't exist are no error: nothing happens.</summary>
public static unsafe class Inventory
{
    /// <summary>As a count: as many as there are.</summary>
    public const int All = int.MaxValue;

    /// <summary>Gives the entity an inventory if it has none, and slots. accepts = a tag that the items must have. Returns
    /// the place of the first new one.</summary>
    public static int AddSlots(App app, Entity e, int count, string? accepts = null) =>
        Place(Native.InventoryAddSlots(app.Raw, e.Value, count, accepts)) ?? throw App.LastError(-1);
    /// <summary>The same with an equipment slot.</summary>
    public static int AddEquipment(App app, Entity e, string name, string? accepts = null) =>
        Place(Native.InventoryAddEquipment(app.Raw, e.Value, name, accepts)) ?? throw App.LastError(-1);

    /// <summary>As they are now.</summary>
    public static InventorySlot[] Slots(App app, Entity e)
    {
        var all = new InventorySlot[Native.InventorySlotCount(app.Raw, e.Value)];
        for (int i = 0; i < all.Length; ++i) all[i] = Slot(app, e, i)!.Value;
        return all;
    }
    public static InventorySlot? Slot(App app, Entity e, int slot)
    {
        var r = new NativeInventorySlot { StructSize = (nuint)sizeof(NativeInventorySlot) };
        if (Native.InventoryGetSlot(app.Raw, e.Value, slot, &r) != 0) return null;
        return new InventorySlot(Items.Text(r.Item), r.Count, Items.Maybe(r.Instance), Items.Text(r.Name),
            Items.Text(r.Accepts), r.Equips != 0);
    }
    /// <summary>The place of an equipment slot, or null.</summary>
    public static int? Find(App app, Entity e, string name) => Place(Native.InventoryFind(app.Raw, e.Value, name));

    /// <summary>How many there are, not in equipment slots.</summary>
    public static int Count(App app, Entity e, string item) => Native.InventoryCount(app.Raw, e.Value, item);
    /// <summary>How many Give could put.</summary>
    public static int Room(App app, Entity e, string item) => Native.InventoryRoom(app.Raw, e.Value, item);
    /// <summary>Returns how many there was room for.</summary>
    public static int Give(App app, Entity e, string item, int count = 1) =>
        Native.InventoryGive(app.Raw, e.Value, item, count);
    /// <summary>One that isn't like the others of its name: instance is an entity of the game's with its durability, its
    /// enchantments… It doesn't stack. False if there is no room.</summary>
    public static bool GiveInstance(App app, Entity e, string item, Entity instance) =>
        Native.InventoryGiveInstance(app.Raw, e.Value, item, instance.Value);
    /// <summary>Returns how many it had.</summary>
    public static int Take(App app, Entity e, string item, int count = 1) =>
        Native.InventoryTake(app.Raw, e.Value, item, count);
    /// <summary>Returns how many there were in that slot.</summary>
    public static int Discard(App app, Entity e, int slot, int count = All) =>
        Native.InventoryDiscard(app.Raw, e.Value, slot, count);

    /// <summary>What a drag and drop does: into an empty slot, onto a stack of the same, or it changes places with something
    /// else. Returns how many moved.</summary>
    public static int Move(App app, Entity from, int fromSlot, Entity to, int toSlot, int count = All) =>
        Native.InventoryMove(app.Raw, from.Value, fromSlot, to.Value, toSlot, count);
    /// <summary>Puts a part of a stack in an empty slot, and returns that, or null.</summary>
    public static int? Split(App app, Entity e, int slot, int count) =>
        Place(Native.InventorySplit(app.Raw, e.Value, slot, count));
    /// <summary>Into the first equipment slot that accepts it: returns that, or null.</summary>
    public static int? Equip(App app, Entity e, int slot) => Place(Native.InventoryEquip(app.Raw, e.Value, slot));
    /// <summary>Returns where it went, or null.</summary>
    public static int? Unequip(App app, Entity e, int slot) => Place(Native.InventoryUnequip(app.Raw, e.Value, slot));
    /// <summary>Puts the effects of the item on target (null = on whoever uses it). False, and it isn't used up, if none
    /// could be put.</summary>
    public static bool Use(App app, Entity e, int slot, Entity? target = null) =>
        Native.InventoryUse(app.Raw, e.Value, slot, (target ?? Entity.Null).Value);
    /// <summary>Joins stacks and puts them in order.</summary>
    public static void Sort(App app, Entity e) => Native.InventorySort(app.Raw, e.Value);
    /// <summary>Of everything, also what it wears.</summary>
    public static float Weight(App app, Entity e) => Native.InventoryWeight(app.Raw, e.Value);

    private static int? Place(int slot) => slot < 0 ? null : slot;
}
