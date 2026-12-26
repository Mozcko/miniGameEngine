// Crash reports (#539): when the program dies, a text file with the reason, the stack, the last log messages and notes.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

public static class CrashReports
{
    private static bool s_hooked;

    /// <summary>The folder of the player for saves and settings, created if missing.</summary>
    public static string? UserDataPath(string organization, string application) =>
        Marshal.PtrToStringUTF8(Native.UserDataPath(organization, application));

    /// <summary>As early as possible, on the main thread. Exceptions that nobody catches get a report, and fatal errors of
    /// the engine. directory: created when there is something to write; only the newest maxReports are kept (0: all).
    /// signals: also for crashes in native code. Off by default, because .NET uses the same signals for its own
    /// exceptions: a NullReferenceException that is caught would get a report too.</summary>
    public static void Install(string directory, string application = "", int maxReports = 10, bool signals = false)
    {
        App.Check(Native.CrashReportsInstall(directory, application, maxReports, signals));
        if (s_hooked) return;
        s_hooked = true;
        AppDomain.CurrentDomain.UnhandledException += (_, e) => Write(e.ExceptionObject.ToString() ?? "exception");
    }
    public static void Remove() => Native.CrashReportsRemove();
    /// <summary>A line of the report: the level, the seed... Up to 32 keys; null or "" removes one.</summary>
    public static void SetNote(string key, string? value) => Native.CrashReportsNote(key, value);
    /// <summary>Writes one now, for errors that the game catches. null: they aren't installed.</summary>
    public static string? Write(string reason) => Marshal.PtrToStringUTF8(Native.CrashReportsWrite(reason));
    /// <summary>The newest one in a directory, to tell the player about it.</summary>
    public static string? Newest(string directory) => Marshal.PtrToStringUTF8(Native.CrashReportsNewest(directory));
}
