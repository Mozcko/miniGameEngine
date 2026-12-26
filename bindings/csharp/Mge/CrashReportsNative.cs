// C declarations of crash reports (#539); see CrashReports.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_user_data_path", StringMarshalling = StringMarshalling.Utf8)] public static partial nint UserDataPath(string organization, string application);
    [LibraryImport(Library, EntryPoint = "mge_crash_reports_install", StringMarshalling = StringMarshalling.Utf8)] public static partial int CrashReportsInstall(string directory, string application, int maxReports, [MarshalAs(UnmanagedType.U1)] bool signals);
    [LibraryImport(Library, EntryPoint = "mge_crash_reports_remove")] public static partial void CrashReportsRemove();
    [LibraryImport(Library, EntryPoint = "mge_crash_reports_note", StringMarshalling = StringMarshalling.Utf8)] public static partial void CrashReportsNote(string key, string? value);
    [LibraryImport(Library, EntryPoint = "mge_crash_reports_write", StringMarshalling = StringMarshalling.Utf8)] public static partial nint CrashReportsWrite(string reason);
    [LibraryImport(Library, EntryPoint = "mge_crash_reports_newest", StringMarshalling = StringMarshalling.Utf8)] public static partial nint CrashReportsNewest(string directory);
}
