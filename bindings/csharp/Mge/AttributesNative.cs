// Raw P/Invoke declarations for attributes and modifiers in mge_c.h (#513). Use the safe API in Attributes.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeAttribute
{
    public nuint StructSize;
    public byte* Name;
    public float Base, Min, Max;
    public byte* MaxFrom;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeModifier
{
    public nuint StructSize;
    public byte* Attribute;
    public int Op;
    public float Value, Duration;
    public byte* Source;
    public int Priority;
    public float Remaining;
    public uint Id;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_attribute_default")] public static partial void AttributeDefault(NativeAttribute* attribute);
    [LibraryImport(Library, EntryPoint = "mge_modifier_default")] public static partial void ModifierDefault(NativeModifier* modifier);
    [LibraryImport(Library, EntryPoint = "mge_attributes_define")] public static partial int AttributesDefine(nint app, ulong entity, NativeAttribute* attribute);
    [LibraryImport(Library, EntryPoint = "mge_attributes_remove", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttributesRemove(nint app, ulong entity, string? name);
    [LibraryImport(Library, EntryPoint = "mge_attributes_count")] public static partial int AttributesCount(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_attributes_get")] public static partial int AttributesGet(nint app, ulong entity, int index, NativeAttribute* attribute);
    [LibraryImport(Library, EntryPoint = "mge_attributes_value", StringMarshalling = StringMarshalling.Utf8)] public static partial float AttributesValue(nint app, ulong entity, string name, float missing);
    [LibraryImport(Library, EntryPoint = "mge_attributes_base", StringMarshalling = StringMarshalling.Utf8)] public static partial float AttributesBase(nint app, ulong entity, string name, float missing);
    [LibraryImport(Library, EntryPoint = "mge_attributes_set_base", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttributesSetBase(nint app, ulong entity, string name, float value);
    [LibraryImport(Library, EntryPoint = "mge_attributes_change", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttributesChange(nint app, ulong entity, string name, float by, float* changed);
    [LibraryImport(Library, EntryPoint = "mge_attributes_add_modifier")] public static partial uint AttributesAddModifier(nint app, ulong entity, NativeModifier* modifier);
    [LibraryImport(Library, EntryPoint = "mge_attributes_remove_modifier")] public static partial int AttributesRemoveModifier(nint app, ulong entity, uint id);
    [LibraryImport(Library, EntryPoint = "mge_attributes_remove_modifiers", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttributesRemoveModifiers(nint app, ulong entity, string source);
    [LibraryImport(Library, EntryPoint = "mge_attributes_update_modifier")] public static partial int AttributesUpdateModifier(nint app, ulong entity, uint id, float value, float remaining);
    [LibraryImport(Library, EntryPoint = "mge_attributes_modifier_count")] public static partial int AttributesModifierCount(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_attributes_get_modifier")] public static partial int AttributesGetModifier(nint app, ulong entity, int index, NativeModifier* modifier);
    [LibraryImport(Library, EntryPoint = "mge_attributes_on_change")] public static partial ulong AttributesOnChange(nint app, delegate* unmanaged<ulong, byte*, float, float, nint, void> fn, nint user);
}
