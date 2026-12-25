// Quests and objectives (#516). What quests there are is data: JSON with "format": "mge-quests"
// (docs/schemas/quests.schema.json, checked by `mge validate`). The game says what happens (Report), how things are
// (Set), or that an objective is done (Complete); the log finds out what that means and tells it in events.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

public enum QuestState
{
    /// <summary>Not started, or there is no such quest.</summary>
    Inactive = 0,
    Active = 1,
    Done = 2,
    Failed = 3,
    /// <summary>Objectives only: another way was taken, or the quest ended without it.</summary>
    Skipped = 4,
}

/// <summary>What the data says, and how far it is. Title: for the player. Data: the "data" that the game wrote in the
/// file, as JSON; "null" if it has none. Objectives: as in the file.</summary>
public sealed record QuestInfo(string Title, string Description, string Data, QuestState State,
    IReadOnlyList<QuestObjective> Objectives);

/// <summary>Count: of Times, which is 0 if it doesn't count. Left: seconds until it fails, with a time limit.</summary>
public readonly record struct QuestObjective(string Name, string Title, string Description, string Data,
    QuestState State, int Count, int Times, float Left, bool Optional);

public enum QuestEventKind
{
    Started = 0,
    /// <summary>It counted. Objectives only.</summary>
    Progress = 1,
    Done = 2,
    Failed = 3,
    /// <summary>Objectives only.</summary>
    Skipped = 4,
}

/// <summary>Objective: "" = the quest itself.</summary>
public readonly record struct QuestEvent(QuestEventKind Kind, string Quest, string Objective, int Count, int Times);

internal sealed record QuestCallback(Action<QuestEvent> Handler);

/// <summary>Quests that don't exist are no error: nothing happens.</summary>
public static unsafe class Quests
{
    /// <summary>The file takes the place of the one before; quests that are active go on with the new data. With mistakes
    /// in it nothing changes, and the exception says where they are.</summary>
    public static void Load(App app, string path) => App.Check(Native.QuestsLoad(app.Raw, path));
    /// <summary>The same from a string, on top of the file: quests of the same name replace those.</summary>
    public static void Add(App app, string json) => App.Check(Native.QuestsAdd(app.Raw, json));

    /// <summary>Not started yet, and what it needs is there.</summary>
    public static bool CanStart(App app, string quest) => Native.QuestCanStart(app.Raw, quest);
    /// <summary>False if it can't.</summary>
    public static bool Start(App app, string quest) => Native.QuestStart(app.Raw, quest);
    /// <summary>An active one, or false. Without an objective: the whole quest, whatever is left of it.</summary>
    public static bool Complete(App app, string quest, string? objective = null) =>
        Native.QuestComplete(app.Raw, quest, objective);
    /// <summary>The same.</summary>
    public static bool Fail(App app, string quest, string? objective = null) =>
        Native.QuestFail(app.Raw, quest, objective);
    /// <summary>As if it had never started.</summary>
    public static bool Reset(App app, string quest) => Native.QuestReset(app.Raw, quest);

    /// <summary>Something happened: ("killed", "wolf"). Returns how many objectives counted it.</summary>
    public static int Report(App app, string happened, string? subject = null, int times = 1) =>
        Native.QuestsReport(app.Raw, happened, subject, times);
    /// <summary>What the "when" and "failWhen" of the data look at.</summary>
    public static void Set(App app, string variable, double value) => Native.QuestsSetNumber(app.Raw, variable, value);
    public static void Set(App app, string variable, bool value) => Native.QuestsSetBool(app.Raw, variable, value);
    public static void Set(App app, string variable, string value) => Native.QuestsSetString(app.Raw, variable, value);
    /// <summary>0 if nobody has set it.</summary>
    public static double GetNumber(App app, string variable) => Native.QuestsGetNumber(app.Raw, variable);
    /// <summary>False if nobody has set it.</summary>
    public static bool GetBool(App app, string variable) => Native.QuestsGetBool(app.Raw, variable);
    /// <summary>"" if nobody has set it.</summary>
    public static string GetString(App app, string variable) =>
        Items.Text(Native.QuestsGetString(app.Raw, variable));

    /// <summary>Of the quest, without an objective.</summary>
    public static QuestState State(App app, string quest, string? objective = null) =>
        (QuestState)Native.QuestGetState(app.Raw, quest, objective);
    /// <summary>The names of the quests that have started, in that order.</summary>
    public static string[] Started(App app)
    {
        var names = new string[Native.QuestsCount(app.Raw)];
        for (int i = 0; i < names.Length; ++i) names[i] = Items.Text(Native.QuestsName(app.Raw, i));
        return names;
    }
    /// <summary>What the data says about it and how far it is, or null.</summary>
    public static QuestInfo? Info(App app, string quest)
    {
        var r = new NativeQuestInfo { StructSize = (nuint)sizeof(NativeQuestInfo) };
        if (Native.QuestGetInfo(app.Raw, quest, &r) != 0) return null;
        // The strings are good until the next call
        var objectives = new QuestObjective[r.ObjectiveCount];
        var info = new QuestInfo(Items.Text(r.Title), Items.Text(r.Description), Items.Text(r.Data),
            (QuestState)r.State, objectives);
        for (int i = 0; i < objectives.Length; ++i)
        {
            var o = new NativeQuestObjective { StructSize = (nuint)sizeof(NativeQuestObjective) };
            App.Check(Native.QuestGetObjective(app.Raw, quest, i, &o));
            objectives[i] = new QuestObjective(Items.Text(o.Name), Items.Text(o.Title), Items.Text(o.Description),
                Items.Text(o.Data), (QuestState)o.State, o.Count, o.Times, o.Left, o.Optional != 0);
        }
        return info;
    }

    /// <summary>How far the player is, and the variables, as JSON.</summary>
    public static string Save(App app) => Items.Text(Native.QuestsSave(app.Raw));
    /// <summary>False, and nothing changes, if it isn't something that Save returned.</summary>
    public static bool Restore(App app, string state) => Native.QuestsRestore(app.Raw, state);

    /// <summary>Before a dialogue goes on: the quests get its variables, and it gets "active", "done"… in $quest_wolves
    /// and $quest_wolves_hunt, for its &lt;&lt;if&gt;&gt;s.</summary>
    public static void ShareWithDialogue(App app, Dialogue dialogue) =>
        Native.QuestsShareWithDialogue(app.Raw, dialogue.Handle);
    /// <summary>&lt;&lt;quest start wolves&gt;&gt;, complete wolves [reward], fail wolves [hunt], reset wolves, report
    /// talked shepherd [3]. Call it at DialogueStep.Command: false if it's another command. It shares before and after
    /// that.</summary>
    public static bool RunCommand(App app, Dialogue dialogue) => Native.QuestsRunCommand(app.Raw, dialogue.Handle);

    /// <summary>Calls handler after Update for each event, until App.Unsubscribe or the app ends.</summary>
    public static Subscription? OnEvent(App app, Action<QuestEvent> handler)
    {
        int key = AppCallbacksStore.Add(new QuestCallback(handler));
        ulong sub = Native.QuestsOnEvent(app.Raw, &Happened, key);
        if (sub == 0)
        {
            AppCallbacksStore.Remove(key);
            return null;
        }
        AppCallbacksStore.TrackSubscription(sub, key);
        return new Subscription(sub);
    }

    [UnmanagedCallersOnly]
    private static void Happened(NativeQuestEvent* e, nint user)
    {
        if (AppCallbacksStore.Get((int)user) is not QuestCallback c) return;
        var happened = new QuestEvent((QuestEventKind)e->Kind, Items.Text(e->Quest), Items.Text(e->Objective), e->Count,
            e->Times);
        AppCallbacksStore.Guard(() => c.Handler(happened));
    }
}
