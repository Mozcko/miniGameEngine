// C declarations of video files (#532); see Videos.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [StructLayout(LayoutKind.Sequential)]
    public struct VideoParams
    {
        public nuint StructSize;
        public float Volume;
        public byte Loop, Paused, Silent;
        public int FramesAhead;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct VideoInfoData
    {
        public int Width, Height;
        public float PixelAspect;
        public double FrameRate, Seconds;
        public byte HasAudio;
    }

    [LibraryImport(Library, EntryPoint = "mge_video_params_default")] public static partial void VideoParamsDefault(out VideoParams parameters);
    [LibraryImport(Library, EntryPoint = "mge_video_open", StringMarshalling = StringMarshalling.Utf8)] public static partial nint VideoOpen(nint app, string path, in VideoParams parameters);
    [LibraryImport(Library, EntryPoint = "mge_video_destroy")] public static partial void VideoDestroy(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_update")][return: MarshalAs(UnmanagedType.U1)] public static partial bool VideoUpdate(nint video, float dt);
    [LibraryImport(Library, EntryPoint = "mge_video_texture")] public static partial nint VideoTexture(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_pixels")] public static partial byte* VideoPixels(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_play")] public static partial void VideoPlay(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_pause")] public static partial void VideoPause(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_seek")] public static partial void VideoSeek(nint video, double seconds);
    [LibraryImport(Library, EntryPoint = "mge_video_set_loop")] public static partial void VideoSetLoop(nint video, [MarshalAs(UnmanagedType.U1)] bool loop);
    [LibraryImport(Library, EntryPoint = "mge_video_set_volume")] public static partial void VideoSetVolume(nint video, float volume);
    [LibraryImport(Library, EntryPoint = "mge_video_is_playing")][return: MarshalAs(UnmanagedType.U1)] public static partial bool VideoIsPlaying(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_ended")][return: MarshalAs(UnmanagedType.U1)] public static partial bool VideoEnded(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_time")] public static partial double VideoTime(nint video);
    [LibraryImport(Library, EntryPoint = "mge_video_get_info")][return: MarshalAs(UnmanagedType.U1)] public static partial bool VideoGetInfo(nint video, out VideoInfoData info);
}
