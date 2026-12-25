// Raw P/Invoke declarations for abilities, effects and tags in mge_c.h (#514). Use the safe API in Abilities.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeAbilityStatus
{
    public nuint StructSize;
    public int Check;
    public int Charges, MaxCharges;
    public float Recharge, Cooldown;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeActiveEffect
{
    public nuint StructSize;
    public uint Id;
    public byte* Effect;
    public ulong Source;
    public int Stacks;
    public float Duration, Remaining;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeAbilityEvent
{
    public int Kind;
    public ulong Entity, Other;
    public byte* Name;
    public int Stacks;
    public int Reason;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_abilities_load", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilitiesLoad(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_abilities_add", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilitiesAdd(nint app, string json);
    [LibraryImport(Library, EntryPoint = "mge_ability_grant", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilityGrant(nint app, ulong entity, string ability);
    [LibraryImport(Library, EntryPoint = "mge_ability_revoke", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilityRevoke(nint app, ulong entity, string ability);
    [LibraryImport(Library, EntryPoint = "mge_ability_count")] public static partial int AbilityCount(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_ability_name")] public static partial byte* AbilityName(nint app, ulong entity, int index);
    [LibraryImport(Library, EntryPoint = "mge_ability_cast", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilityCast(nint app, ulong entity, string ability, ulong target);
    [LibraryImport(Library, EntryPoint = "mge_ability_can_cast", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilityCanCast(nint app, ulong entity, string ability, ulong target);
    [LibraryImport(Library, EntryPoint = "mge_ability_cancel")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool AbilityCancel(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_ability_casting")] public static partial byte* AbilityCasting(nint app, ulong entity, float* time, float* left);
    [LibraryImport(Library, EntryPoint = "mge_ability_get_status", StringMarshalling = StringMarshalling.Utf8)] public static partial int AbilityGetStatus(nint app, ulong entity, string ability, NativeAbilityStatus* status);
    [LibraryImport(Library, EntryPoint = "mge_effect_apply", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool EffectApply(nint app, ulong target, string effect, ulong source);
    [LibraryImport(Library, EntryPoint = "mge_effect_remove", StringMarshalling = StringMarshalling.Utf8)] public static partial int EffectRemove(nint app, ulong entity, string effect);
    [LibraryImport(Library, EntryPoint = "mge_effect_remove_tagged", StringMarshalling = StringMarshalling.Utf8)] public static partial int EffectRemoveTagged(nint app, ulong entity, string tag);
    [LibraryImport(Library, EntryPoint = "mge_effect_remove_id")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool EffectRemoveId(nint app, ulong entity, uint id);
    [LibraryImport(Library, EntryPoint = "mge_effect_count")] public static partial int EffectCount(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_effect_get")] public static partial int EffectGet(nint app, ulong entity, int index, NativeActiveEffect* effect);
    [LibraryImport(Library, EntryPoint = "mge_tag_add", StringMarshalling = StringMarshalling.Utf8)] public static partial int TagAdd(nint app, ulong entity, string tag);
    [LibraryImport(Library, EntryPoint = "mge_tag_remove", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool TagRemove(nint app, ulong entity, string tag);
    [LibraryImport(Library, EntryPoint = "mge_tag_has", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool TagHas(nint app, ulong entity, string tag);
    [LibraryImport(Library, EntryPoint = "mge_abilities_on_event")] public static partial ulong AbilitiesOnEvent(nint app, delegate* unmanaged<NativeAbilityEvent*, nint, void> fn, nint user);
}
