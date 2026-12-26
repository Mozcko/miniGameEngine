// Video files on textures, with sound (#532).
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>What is in the file. PixelAspect: how wide its pixels are for their height; 1 in almost every file.</summary>
public readonly record struct VideoInfo(int Width, int Height, float PixelAspect, double FrameRate, double Seconds, bool HasAudio);

/// <summary>A video whose pictures follow its sound, released by Dispose (or the finalizer). MPEG-1 with MP2 sound:
/// ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg out.mpg</summary>
public sealed class Video : SafeHandle
{
    private Texture? _texture;

    private Video(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.VideoDestroy(handle);
        return true;
    }

    /// <summary>Relative to the asset root, also in packs. paused: at the first picture, until Play. framesAhead: decoded in
    /// advance, for scenes that are slow to decode. Throws if it can't be played.</summary>
    public static Video Open(App app, string path, bool loop = false, float volume = 1, bool paused = false,
        bool silent = false, int framesAhead = 4)
    {
        Native.VideoParamsDefault(out var data);
        data.Loop = (byte)(loop ? 1 : 0);
        data.Volume = volume;
        data.Paused = (byte)(paused ? 1 : 0);
        data.Silent = (byte)(silent ? 1 : 0);
        data.FramesAhead = framesAhead;
        var raw = Native.VideoOpen(app.Raw, path, data);
        if (raw == 0) throw App.LastError(-1);
        return new Video(raw);
    }

    /// <summary>Each frame, in Game.Update, with the time since the last one. true: there is a new picture.</summary>
    public bool Update(float dt) => Native.VideoUpdate(handle, dt);
    /// <summary>The picture, for App.Image and materials; of the video, so there is no need to dispose it. null until the
    /// first one is decoded, a few milliseconds after opening it, and in headless apps.</summary>
    public Texture? Texture
    {
        get
        {
            var raw = Native.VideoTexture(handle);
            if (raw == 0) return null;
            return _texture ??= Mge.Texture.Borrow(raw);
        }
    }
    /// <summary>The same as RGBA8, the first row at the top; empty without one. Until the next Update.</summary>
    public unsafe ReadOnlySpan<byte> Pixels
    {
        get
        {
            var pixels = Native.VideoPixels(handle);
            var info = Info;
            return pixels is null ? default : new ReadOnlySpan<byte>(pixels, info.Width * info.Height * 4);
        }
    }
    /// <summary>From the start if it had ended.</summary>
    public void Play() => Native.VideoPlay(handle);
    public void Pause() => Native.VideoPause(handle);
    public void Seek(double seconds) => Native.VideoSeek(handle, seconds);
    public void SetLoop(bool loop) => Native.VideoSetLoop(handle, loop);
    public void SetVolume(float volume) => Native.VideoSetVolume(handle, volume);
    public bool Playing => Native.VideoIsPlaying(handle);
    public bool Ended => Native.VideoEnded(handle);
    /// <summary>Seconds, for subtitles.</summary>
    public double Time => Native.VideoTime(handle);
    /// <summary>All zero after the app has ended.</summary>
    public VideoInfo Info
    {
        get
        {
            Native.VideoGetInfo(handle, out var data);
            return new VideoInfo(data.Width, data.Height, data.PixelAspect, data.FrameRate, data.Seconds, data.HasAudio != 0);
        }
    }
}
