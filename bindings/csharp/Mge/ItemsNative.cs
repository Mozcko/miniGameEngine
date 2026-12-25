// Raw P/Invoke declarations for items and inventories in mge_c.h (#515). Use the safe API in Items.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeItemInfo
{
    public nuint StructSize;
    public byte* Title;
    public byte* Description;
    public int MaxStack;
    public float Weight;
    public byte* Data;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeInventorySlot
{
    public nuint StructSize;
    public byte* Item;
    public int Count;
    public ulong Instance;
    public byte* Name;
    public byte* Accepts;
    public byte Equips;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeItemEvent
{
    public int Kind;
    public ulong Entity;
    public byte* Item;
    public int Count;
    public int Slot;
    public ulong Instance;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_items_load", StringMarshalling = StringMarshalling.Utf8)] public static partial int ItemsLoad(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_items_add", StringMarshalling = StringMarshalling.Utf8)] public static partial int ItemsAdd(nint app, string json);
    [LibraryImport(Library, EntryPoint = "mge_item_get_info", StringMarshalling = StringMarshalling.Utf8)] public static partial int ItemGetInfo(nint app, string item, NativeItemInfo* info);
    [LibraryImport(Library, EntryPoint = "mge_inventory_add_slots", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryAddSlots(nint app, ulong entity, int count, string? accepts);
    [LibraryImport(Library, EntryPoint = "mge_inventory_add_equipment", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryAddEquipment(nint app, ulong entity, string name, string? accepts);
    [LibraryImport(Library, EntryPoint = "mge_inventory_slot_count")] public static partial int InventorySlotCount(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_inventory_get_slot")] public static partial int InventoryGetSlot(nint app, ulong entity, int slot, NativeInventorySlot* info);
    [LibraryImport(Library, EntryPoint = "mge_inventory_find", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryFind(nint app, ulong entity, string name);
    [LibraryImport(Library, EntryPoint = "mge_inventory_count", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryCount(nint app, ulong entity, string item);
    [LibraryImport(Library, EntryPoint = "mge_inventory_room", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryRoom(nint app, ulong entity, string item);
    [LibraryImport(Library, EntryPoint = "mge_inventory_give", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryGive(nint app, ulong entity, string item, int count);
    [LibraryImport(Library, EntryPoint = "mge_inventory_give_instance", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool InventoryGiveInstance(nint app, ulong entity, string item, ulong instance);
    [LibraryImport(Library, EntryPoint = "mge_inventory_take", StringMarshalling = StringMarshalling.Utf8)] public static partial int InventoryTake(nint app, ulong entity, string item, int count);
    [LibraryImport(Library, EntryPoint = "mge_inventory_discard")] public static partial int InventoryDiscard(nint app, ulong entity, int slot, int count);
    [LibraryImport(Library, EntryPoint = "mge_inventory_move")] public static partial int InventoryMove(nint app, ulong from, int fromSlot, ulong to, int toSlot, int count);
    [LibraryImport(Library, EntryPoint = "mge_inventory_split")] public static partial int InventorySplit(nint app, ulong entity, int slot, int count);
    [LibraryImport(Library, EntryPoint = "mge_inventory_equip")] public static partial int InventoryEquip(nint app, ulong entity, int slot);
    [LibraryImport(Library, EntryPoint = "mge_inventory_unequip")] public static partial int InventoryUnequip(nint app, ulong entity, int slot);
    [LibraryImport(Library, EntryPoint = "mge_inventory_use")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool InventoryUse(nint app, ulong entity, int slot, ulong target);
    [LibraryImport(Library, EntryPoint = "mge_inventory_sort")] public static partial void InventorySort(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_inventory_weight")] public static partial float InventoryWeight(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_items_on_event")] public static partial ulong ItemsOnEvent(nint app, delegate* unmanaged<NativeItemEvent*, nint, void> fn, nint user);
}
