// Attributes and modifiers (#513): health, strength, speed... as numbers with a name, and what changes them for a
// while or until it is taken off. The app takes time off the modifiers in each fixed step, before FixedUpdate.
using System.Runtime.InteropServices;
using System.Text;
using Mge.Interop;

namespace Mge;

/// <summary>An attribute, without limits unless they are set. MaxFrom: the value of that other attribute is also a
/// maximum.</summary>
public record struct AttributeDesc(string Name, float Base, float Min = float.NegativeInfinity,
    float Max = float.PositiveInfinity, string? MaxFrom = null);

/// <summary>A value is (base + every Add) × (1 + every Percent) × each Multiply; an Override replaces all of that; then
/// come the limits.</summary>
public enum ModifierOp
{
    Add = 0,
    /// <summary>0.2 = +20 %. Two of them make +40 %.</summary>
    Percent = 1,
    Multiply = 2,
    /// <summary>The one with the highest priority wins, and of those the last one added.</summary>
    Override = 3,
}

/// <summary>What changes an attribute, which may be one that is defined later, or never. Duration in seconds, 0 = until
/// it is removed. Source = what it comes from, to remove all of its modifiers at once. Priority: between
/// overrides.</summary>
public record struct Modifier(string Attribute, ModifierOp Op, float Value, float Duration = 0, string Source = "",
    int Priority = 0);

public readonly record struct ModifierId(uint Value);

/// <summary>A modifier that an entity has, and its seconds left.</summary>
public readonly record struct ActiveModifier(ModifierId Id, Modifier Modifier, float Remaining);

public delegate void AttributeListener(Entity entity, string attribute, float before, float after);

internal sealed record AttributeCallback(AttributeListener Handler);

/// <summary>The attributes of an entity and their modifiers.</summary>
public static unsafe class Attributes
{
    /// <summary>Adds an attribute to the entity, or replaces the one of that name.</summary>
    public static void Define(App app, Entity e, AttributeDesc attribute)
    {
        fixed (byte* name = Text(attribute.Name), maxFrom = Text(attribute.MaxFrom))
        {
            var r = new NativeAttribute
            {
                StructSize = (nuint)sizeof(NativeAttribute), Name = name, Base = attribute.Base, Min = attribute.Min,
                Max = attribute.Max, MaxFrom = maxFrom,
            };
            App.Check(Native.AttributesDefine(app.Raw, e.Value, &r));
        }
    }
    public static bool Remove(App app, Entity e, string name) => Native.AttributesRemove(app.Raw, e.Value, name) == 0;
    /// <summary>All of the entity's attributes, and their modifiers.</summary>
    public static bool RemoveAll(App app, Entity e) => Native.AttributesRemove(app.Raw, e.Value, null) == 0;

    /// <summary>Those of the entity, in the order in which they were defined.</summary>
    public static AttributeDesc[] All(App app, Entity e)
    {
        var all = new AttributeDesc[Native.AttributesCount(app.Raw, e.Value)];
        for (int i = 0; i < all.Length; ++i)
        {
            var r = new NativeAttribute { StructSize = (nuint)sizeof(NativeAttribute) };
            App.Check(Native.AttributesGet(app.Raw, e.Value, i, &r));
            all[i] = new AttributeDesc(Text(r.Name) ?? "", r.Base, r.Min, r.Max, Text(r.MaxFrom));
        }
        return all;
    }

    /// <summary>With the modifiers; null if the entity has no such attribute.</summary>
    public static float? Value(App app, Entity e, string name) =>
        Number(Native.AttributesValue(app.Raw, e.Value, name, float.NaN));
    /// <summary>Without them.</summary>
    public static float? Base(App app, Entity e, string name) =>
        Number(Native.AttributesBase(app.Raw, e.Value, name, float.NaN));
    /// <summary>The base stays within the limits.</summary>
    public static void SetBase(App app, Entity e, string name, float value) =>
        App.Check(Native.AttributesSetBase(app.Raw, e.Value, name, value));
    /// <summary>Damage, healing, experience... Moves the base, and returns how much of `by` there was room for.</summary>
    public static float Change(App app, Entity e, string name, float by)
    {
        float changed;
        App.Check(Native.AttributesChange(app.Raw, e.Value, name, by, &changed));
        return changed;
    }

    /// <summary>Null without an attribute, or with a value or a duration that makes no sense.</summary>
    public static ModifierId? AddModifier(App app, Entity e, Modifier modifier)
    {
        fixed (byte* attribute = Text(modifier.Attribute), source = Text(modifier.Source))
        {
            var r = new NativeModifier
            {
                StructSize = (nuint)sizeof(NativeModifier), Attribute = attribute, Op = (int)modifier.Op,
                Value = modifier.Value, Duration = modifier.Duration, Source = source, Priority = modifier.Priority,
            };
            uint id = Native.AttributesAddModifier(app.Raw, e.Value, &r);
            return id == 0 ? null : new ModifierId(id);
        }
    }
    public static bool RemoveModifier(App app, Entity e, ModifierId id) =>
        Native.AttributesRemoveModifier(app.Raw, e.Value, id.Value) == 0;
    /// <summary>Returns how many came from that source.</summary>
    public static int RemoveModifiers(App app, Entity e, string source) =>
        Native.AttributesRemoveModifiers(app.Raw, e.Value, source);
    /// <summary>Its value, and how long it still lasts (0 = until it is removed).</summary>
    public static void UpdateModifier(App app, Entity e, ModifierId id, float value, float remaining) =>
        App.Check(Native.AttributesUpdateModifier(app.Raw, e.Value, id.Value, value, remaining));
    /// <summary>Those of the entity, in the order in which they were added.</summary>
    public static ActiveModifier[] Modifiers(App app, Entity e)
    {
        var all = new ActiveModifier[Native.AttributesModifierCount(app.Raw, e.Value)];
        for (int i = 0; i < all.Length; ++i)
        {
            var r = new NativeModifier { StructSize = (nuint)sizeof(NativeModifier) };
            App.Check(Native.AttributesGetModifier(app.Raw, e.Value, i, &r));
            var modifier = new Modifier(Text(r.Attribute) ?? "", (ModifierOp)r.Op, r.Value, r.Duration,
                Text(r.Source) ?? "", r.Priority);
            all[i] = new ActiveModifier(new ModifierId(r.Id), modifier, r.Remaining);
        }
        return all;
    }

    /// <summary>Calls handler after Update for each value that changed, once however often it did, until
    /// App.Unsubscribe or the app ends.</summary>
    public static Subscription? OnChange(App app, AttributeListener handler)
    {
        int key = AppCallbacksStore.Add(new AttributeCallback(handler));
        ulong sub = Native.AttributesOnChange(app.Raw, &Changed, key);
        if (sub == 0)
        {
            AppCallbacksStore.Remove(key);
            return null;
        }
        AppCallbacksStore.TrackSubscription(sub, key);
        return new Subscription(sub);
    }

    [UnmanagedCallersOnly]
    private static void Changed(ulong entity, byte* attribute, float before, float after, nint user)
    {
        if (AppCallbacksStore.Get((int)user) is not AttributeCallback c) return;
        string name = Text(attribute) ?? "";
        AppCallbacksStore.Guard(() => c.Handler(new Entity(entity), name, before, after));
    }

    private static float? Number(float value) => float.IsNaN(value) ? null : value;
    private static string? Text(byte* text) => Marshal.PtrToStringUTF8((nint)text);
    private static byte[]? Text(string? text) => text == null ? null : Encoding.UTF8.GetBytes(text + '\0');
}
