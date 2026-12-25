// Abilities, effects and tags (#514). What they do is data: JSON with "format": "mge-abilities"
// (docs/schemas/abilities.schema.json, checked by `mge validate`). Costs and changes go to the entity's Attributes.
// The app makes time go by for cooldowns, casts and effects in each fixed step, before FixedUpdate.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Whether an ability can be used, or why not.</summary>
public enum AbilityCheck
{
    Ok = 0,
    /// <summary>There is no such ability in the data.</summary>
    Unknown = 1,
    /// <summary>The entity doesn't have it: Abilities.Grant.</summary>
    NotKnown = 2,
    /// <summary>Something else, or the same.</summary>
    Casting = 3,
    /// <summary>No charge left.</summary>
    Cooldown = 4,
    /// <summary>One that it needs isn't there, or one that blocks it is.</summary>
    Tags = 5,
    /// <summary>Not enough of an attribute.</summary>
    Cost = 6,
    /// <summary>It has effects for a target, and there is none.</summary>
    NoTarget = 7,
}

/// <summary>For the buttons of a HUD. Check: as if there was a target. Recharge: seconds until the next charge is back, 0
/// if none is missing; Cooldown: how long that takes in all.</summary>
public readonly record struct AbilityStatus(AbilityCheck Check, int Charges, int MaxCharges, float Recharge,
    float Cooldown);

/// <summary>An effect that is on an entity, and who caused it. Duration in seconds, 0 = until it is removed.</summary>
public readonly record struct ActiveEffect(uint Id, string Effect, Entity? Source, int Stacks, float Duration,
    float Remaining);

public enum AbilityEventKind
{
    /// <summary>With a cast time.</summary>
    CastStarted = 0,
    /// <summary>Paid for, and its effects are on.</summary>
    Used = 1,
    /// <summary>Reason: Ok = by Abilities.Cancel.</summary>
    CastCancelled = 2,
    /// <summary>Also instant ones.</summary>
    EffectStarted = 3,
    /// <summary>It came again to somebody who had it.</summary>
    EffectAgain = 4,
    EffectEnded = 5,
}

/// <summary>Entity: who uses the ability, or has the effect. Other: the target of the ability, or who caused the
/// effect.</summary>
public readonly record struct AbilityEvent(AbilityEventKind Kind, Entity Entity, Entity? Other, string Name, int Stacks,
    AbilityCheck Reason);

internal sealed record AbilityCallback(Action<AbilityEvent> Handler);

/// <summary>What entities can use, and the effects and tags that are on them.</summary>
public static unsafe class Abilities
{
    /// <summary>The file takes the place of the one before. Loading it again while the game runs changes the effects that
    /// are on, too. With mistakes in it nothing changes, and the exception says where they are.</summary>
    public static void Load(App app, string path) => App.Check(Native.AbilitiesLoad(app.Raw, path));
    /// <summary>The same from a string, on top of the file: abilities and effects of the same name replace
    /// those.</summary>
    public static void Add(App app, string json) => App.Check(Native.AbilitiesAdd(app.Raw, json));

    /// <summary>From now on the entity can use it.</summary>
    public static void Grant(App app, Entity e, string ability) =>
        App.Check(Native.AbilityGrant(app.Raw, e.Value, ability));
    public static bool Revoke(App app, Entity e, string ability) =>
        Native.AbilityRevoke(app.Raw, e.Value, ability) == 0;
    /// <summary>What the entity can use, in the order in which it was granted.</summary>
    public static string[] Known(App app, Entity e)
    {
        var all = new string[Native.AbilityCount(app.Raw, e.Value)];
        for (int i = 0; i < all.Length; ++i) all[i] = Text(Native.AbilityName(app.Raw, e.Value, i)) ?? "";
        return all;
    }

    /// <summary>Uses it, or starts casting it.</summary>
    public static AbilityCheck Cast(App app, Entity e, string ability, Entity? target = null) =>
        (AbilityCheck)Native.AbilityCast(app.Raw, e.Value, ability, Raw(target));
    /// <summary>Whether it could be used now.</summary>
    public static AbilityCheck CanCast(App app, Entity e, string ability, Entity? target = null) =>
        (AbilityCheck)Native.AbilityCanCast(app.Raw, e.Value, ability, Raw(target));
    /// <summary>Stops what the entity is casting, which costs nothing then. False if it was nothing.</summary>
    public static bool Cancel(App app, Entity e) => Native.AbilityCancel(app.Raw, e.Value);
    /// <summary>What the entity is casting, its seconds in all and those left; or null.</summary>
    public static (string Ability, float Time, float Left)? Casting(App app, Entity e)
    {
        float time, left;
        string? name = Text(Native.AbilityCasting(app.Raw, e.Value, &time, &left));
        return name == null ? null : (name, time, left);
    }
    public static AbilityStatus Status(App app, Entity e, string ability)
    {
        var r = new NativeAbilityStatus { StructSize = (nuint)sizeof(NativeAbilityStatus) };
        App.Check(Native.AbilityGetStatus(app.Raw, e.Value, ability, &r));
        return new AbilityStatus((AbilityCheck)r.Check, r.Charges, r.MaxCharges, r.Recharge, r.Cooldown);
    }

    /// <summary>An effect without an ability: a trap, a projectile. False if a tag is missing or blocks it, or it is there
    /// and doesn't stack. source = who caused it.</summary>
    public static bool Apply(App app, Entity target, string effect, Entity? source = null) =>
        Native.EffectApply(app.Raw, target.Value, effect, Raw(source));
    /// <summary>Returns how many effects of that name ended.</summary>
    public static int Remove(App app, Entity e, string effect) => Native.EffectRemove(app.Raw, e.Value, effect);
    /// <summary>The same for the effects that give that tag or a kind of it.</summary>
    public static int RemoveTagged(App app, Entity e, string tag) => Native.EffectRemoveTagged(app.Raw, e.Value, tag);
    public static bool RemoveId(App app, Entity e, uint id) => Native.EffectRemoveId(app.Raw, e.Value, id);
    /// <summary>Those that are on the entity, the oldest one first.</summary>
    public static ActiveEffect[] Effects(App app, Entity e)
    {
        var all = new ActiveEffect[Native.EffectCount(app.Raw, e.Value)];
        for (int i = 0; i < all.Length; ++i)
        {
            var r = new NativeActiveEffect { StructSize = (nuint)sizeof(NativeActiveEffect) };
            App.Check(Native.EffectGet(app.Raw, e.Value, i, &r));
            all[i] = new ActiveEffect(r.Id, Text(r.Effect) ?? "", Maybe(r.Source), r.Stacks, r.Duration, r.Remaining);
        }
        return all;
    }

    /// <summary>Tags are words with dots, "immune.fire". These are the entity's own ones, besides those of its
    /// effects.</summary>
    public static void AddTag(App app, Entity e, string tag) => App.Check(Native.TagAdd(app.Raw, e.Value, tag));
    public static bool RemoveTag(App app, Entity e, string tag) => Native.TagRemove(app.Raw, e.Value, tag);
    /// <summary>That one or a kind of it, its own or of an effect: "status" with "status.burning".</summary>
    public static bool HasTag(App app, Entity e, string tag) => Native.TagHas(app.Raw, e.Value, tag);

    /// <summary>Calls handler after Update for each event, until App.Unsubscribe or the app ends.</summary>
    public static Subscription? OnEvent(App app, Action<AbilityEvent> handler)
    {
        int key = AppCallbacksStore.Add(new AbilityCallback(handler));
        ulong sub = Native.AbilitiesOnEvent(app.Raw, &Happened, key);
        if (sub == 0)
        {
            AppCallbacksStore.Remove(key);
            return null;
        }
        AppCallbacksStore.TrackSubscription(sub, key);
        return new Subscription(sub);
    }

    [UnmanagedCallersOnly]
    private static void Happened(NativeAbilityEvent* e, nint user)
    {
        if (AppCallbacksStore.Get((int)user) is not AbilityCallback c) return;
        var happened = new AbilityEvent((AbilityEventKind)e->Kind, new Entity(e->Entity), Maybe(e->Other),
            Text(e->Name) ?? "", e->Stacks, (AbilityCheck)e->Reason);
        AppCallbacksStore.Guard(() => c.Handler(happened));
    }

    private static ulong Raw(Entity? entity) => (entity ?? Entity.Null).Value;
    private static Entity? Maybe(ulong entity) => entity == Entity.Null.Value ? null : new Entity(entity);
    private static string? Text(byte* text) => Marshal.PtrToStringUTF8((nint)text);
}
