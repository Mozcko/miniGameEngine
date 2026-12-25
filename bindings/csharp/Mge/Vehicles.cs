// Cars and other vehicles with wheels (#511) on top of the rigid bodies in Physics.cs, and a camera that follows them.
// PhysicsWorld.Step drives them.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Which wheels the engine moves.</summary>
public enum VehicleDrive { Rear = 0, Front = 1, All = 2 }

/// <summary>A wheel; Vehicle.CarWheels makes four.</summary>
public record struct VehicleWheel
{
    /// <summary>Where its center is with the spring fully compressed, in the space of the body (-z is forward).</summary>
    public (float X, float Y, float Z) Attach;
    public float Radius;
    /// <summary>Travel of the center below Attach.</summary>
    public float SuspensionLength;
    /// <summary>Share of the steering angle: 1 = front wheels, -0.3 = rear.</summary>
    public float Steering;
    /// <summary>The engine moves it.</summary>
    public bool Driven;
    /// <summary>The handbrake locks it.</summary>
    public bool Handbrake;
    /// <summary>Force that it stands, in times its load.</summary>
    public float Grip;

    public static unsafe VehicleWheel Default
    {
        get
        {
            NativeVehicleWheel r;
            Native.VehicleWheelDefault(&r);
            return FromNative(r);
        }
    }

    internal static unsafe VehicleWheel FromNative(in NativeVehicleWheel r) => new()
    {
        Attach = (r.Attach[0], r.Attach[1], r.Attach[2]), Radius = r.Radius, SuspensionLength = r.SuspensionLength,
        Steering = r.Steering, Driven = r.Driven != 0, Handbrake = r.Handbrake != 0, Grip = r.Grip,
    };

    internal readonly unsafe NativeVehicleWheel ToNative()
    {
        var r = new NativeVehicleWheel
        {
            StructSize = (nuint)sizeof(NativeVehicleWheel), Radius = Radius, SuspensionLength = SuspensionLength,
            Steering = Steering, Driven = (byte)(Driven ? 1 : 0), Handbrake = (byte)(Handbrake ? 1 : 0), Grip = Grip,
        };
        r.Attach[0] = Attach.X;
        r.Attach[1] = Attach.Y;
        r.Attach[2] = Attach.Z;
        return r;
    }
}

/// <summary>Engine, brakes, steering, suspension and tires; Default = the engine's defaults.</summary>
public record struct VehicleDesc
{
    /// <summary>m/s² from standstill; less and less up to TopSpeed.</summary>
    public float Acceleration;
    /// <summary>m/s.</summary>
    public float TopSpeed;
    /// <summary>m/s.</summary>
    public float ReverseSpeed;
    /// <summary>m/s².</summary>
    public float Braking;
    /// <summary>m/s² that it loses without throttle.</summary>
    public float Coasting;
    /// <summary>The engine doesn't make the wheels slide.</summary>
    public bool TractionControl;
    /// <summary>Neither do the brakes.</summary>
    public bool AntiLock;
    /// <summary>Without throttle, it brakes when it's almost stopped.</summary>
    public bool AutoHold;
    /// <summary>Radians.</summary>
    public float MaxSteer;
    /// <summary>Radians per second.</summary>
    public float SteerSpeed;
    /// <summary>At speed, turns the wheels no more than the grip can use.</summary>
    public bool SteerAssist;
    /// <summary>Hz: 1.5 is soft, 4 hard.</summary>
    public float SuspensionFrequency;
    /// <summary>1 = doesn't bounce.</summary>
    public float SuspensionDamping;
    /// <summary>More = lazier tires.</summary>
    public float PeakSlip;
    /// <summary>Share of the grip left when a tire slides: less = drifts more.</summary>
    public float SlideGrip;
    /// <summary>0 = may tip over, 1 = never.</summary>
    public float Stability;
    /// <summary>Extra weight at top speed, in times its own.</summary>
    public float Downforce;

    public static unsafe VehicleDesc Default
    {
        get
        {
            NativeVehicleDesc r;
            Native.VehicleDescDefault(&r);
            return FromNative(r);
        }
    }

    internal static unsafe VehicleDesc FromNative(in NativeVehicleDesc r) => new()
    {
        Acceleration = r.Acceleration, TopSpeed = r.TopSpeed, ReverseSpeed = r.ReverseSpeed, Braking = r.Braking,
        Coasting = r.Coasting, TractionControl = r.TractionControl != 0, AntiLock = r.AntiLock != 0,
        AutoHold = r.AutoHold != 0, MaxSteer = r.MaxSteer, SteerSpeed = r.SteerSpeed,
        SteerAssist = r.SteerAssist != 0, SuspensionFrequency = r.SuspensionFrequency,
        SuspensionDamping = r.SuspensionDamping, PeakSlip = r.PeakSlip, SlideGrip = r.SlideGrip,
        Stability = r.Stability, Downforce = r.Downforce,
    };

    internal readonly unsafe NativeVehicleDesc ToNative()
    {
        var r = new NativeVehicleDesc
        {
            StructSize = (nuint)sizeof(NativeVehicleDesc), Acceleration = Acceleration, TopSpeed = TopSpeed,
            ReverseSpeed = ReverseSpeed, Braking = Braking, Coasting = Coasting,
            TractionControl = (byte)(TractionControl ? 1 : 0), AntiLock = (byte)(AntiLock ? 1 : 0),
            AutoHold = (byte)(AutoHold ? 1 : 0), MaxSteer = MaxSteer, SteerSpeed = SteerSpeed,
            SteerAssist = (byte)(SteerAssist ? 1 : 0), SuspensionFrequency = SuspensionFrequency,
            SuspensionDamping = SuspensionDamping, PeakSlip = PeakSlip, SlideGrip = SlideGrip, Stability = Stability,
            Downforce = Downforce,
        };
        return r;
    }
}

/// <summary>A vehicle after the last step. Speed: m/s forward.</summary>
public readonly record struct VehicleState(float Speed, int WheelCount, int GroundedWheels);

/// <summary>A wheel after the last step, in world space; to draw it, it turns around its local x axis.</summary>
public record struct VehicleWheelState
{
    public (float X, float Y, float Z) Position;
    public (float X, float Y, float Z, float W) Rotation;
    public bool Grounded;
    /// <summary>The body under it; null = voxels, or nothing.</summary>
    public Entity? Ground;
    public (float X, float Y, float Z) ContactPoint, ContactNormal;
    /// <summary>Of the spring.</summary>
    public float Length;
    /// <summary>Radians, right is positive.</summary>
    public float SteerAngle;
    /// <summary>rad/s, forward is positive.</summary>
    public float Spin;
    /// <summary>N.</summary>
    public float Load;
    /// <summary>m/s at which the tire slides: marks, smoke, sound.</summary>
    public float Skid;
}

/// <summary>The vehicle of an entity, which also needs a Transform and a rigid body that rotates.</summary>
public static unsafe class Vehicle
{
    /// <summary>The four wheels of a car: track between left and right, wheelbase between front and rear, attached at
    /// height over the center of the body. Front left, front right, rear left, rear right; the front ones steer.</summary>
    public static VehicleWheel[] CarWheels(float track, float wheelbase, float height, float wheelRadius,
        VehicleDrive drive = VehicleDrive.Rear)
    {
        var r = stackalloc NativeVehicleWheel[4];
        Native.VehicleCarWheels(track, wheelbase, height, wheelRadius, (int)drive, r);
        return [VehicleWheel.FromNative(r[0]), VehicleWheel.FromNative(r[1]), VehicleWheel.FromNative(r[2]), VehicleWheel.FromNative(r[3])];
    }

    /// <summary>Adds or replaces it. wheels null = the ones it has, as they are: to change the rest while it
    /// drives.</summary>
    public static void Set(App app, Entity e, VehicleDesc desc, VehicleWheel[]? wheels = null)
    {
        var d = desc.ToNative();
        var w = wheels is null ? [] : Array.ConvertAll(wheels, x => x.ToNative());
        // An empty array has no address: that would mean the wheels that it has
        if (wheels is { Length: 0 }) throw new ArgumentException("a vehicle needs wheels", nameof(wheels));
        fixed (NativeVehicleWheel* p = w) App.Check(Native.VehicleSet(app.Raw, e.Value, &d, p, (nuint)w.Length));
    }
    public static bool Has(App app, Entity e) => Native.VehicleHas(app.Raw, e.Value);
    public static void Remove(App app, Entity e) => Native.VehicleRemove(app.Raw, e.Value);

    /// <summary>throttle -1 to 1 (against the movement it brakes first), brake 0 to 1, steer -1 to 1 (right is
    /// positive), handbrake 0 to 1. They stay until the next call.</summary>
    public static void SetInput(App app, Entity e, float throttle, float brake = 0, float steer = 0, float handbrake = 0) =>
        App.Check(Native.VehicleSetInput(app.Raw, e.Value, throttle, brake, steer, handbrake));
    /// <summary>What a wheel (null = all) drives on: 1.2 asphalt, 0.6 grass, 0.15 ice.</summary>
    public static void SetGrip(App app, Entity e, float grip, int? wheel = null)
    {
        if (wheel < 0) throw new ArgumentOutOfRangeException(nameof(wheel));
        App.Check(Native.VehicleSetGrip(app.Raw, e.Value, wheel ?? -1, grip));
    }

    public static VehicleState? GetState(App app, Entity e)
    {
        var r = new NativeVehicleState { StructSize = (nuint)sizeof(NativeVehicleState) };
        if (Native.VehicleGetState(app.Raw, e.Value, &r) != 0) return null;
        return new VehicleState(r.Speed, r.WheelCount, r.GroundedWheels);
    }
    /// <summary>Null if there is no such vehicle or wheel.</summary>
    public static VehicleWheelState? GetWheel(App app, Entity e, int wheel)
    {
        var r = new NativeVehicleWheelState { StructSize = (nuint)sizeof(NativeVehicleWheelState) };
        if (Native.VehicleGetWheel(app.Raw, e.Value, wheel, &r) != 0) return null;
        return new VehicleWheelState
        {
            Position = (r.Position[0], r.Position[1], r.Position[2]),
            Rotation = (r.Rotation[0], r.Rotation[1], r.Rotation[2], r.Rotation[3]), Grounded = r.Grounded != 0,
            Ground = r.Ground == Native.NullEntity ? null : new Entity(r.Ground),
            ContactPoint = (r.ContactPoint[0], r.ContactPoint[1], r.ContactPoint[2]),
            ContactNormal = (r.ContactNormal[0], r.ContactNormal[1], r.ContactNormal[2]), Length = r.Length,
            SteerAngle = r.SteerAngle, Spin = r.Spin, Load = r.Load, Skid = r.Skid,
        };
    }
}

/// <summary>Settings of a ChaseCamera; Default = the engine's defaults.</summary>
public record struct ChaseConfig
{
    /// <summary>Behind the target.</summary>
    public float Distance;
    /// <summary>Over it.</summary>
    public float Height;
    /// <summary>Of the point it looks at, over the target.</summary>
    public float LookHeight;
    /// <summary>And how far in front of it.</summary>
    public float LookAhead;
    /// <summary>1/s; 0 or less snaps.</summary>
    public float TurnSmoothing;
    /// <summary>1/s: less = bumps are seen less.</summary>
    public float HeightSmoothing;
    /// <summary>0 = looks where the target points, 1 = where it goes.</summary>
    public float FollowVelocity;
    /// <summary>How much it goes along with hills, 0 to 1.</summary>
    public float Slope;
    /// <summary>Degrees, vertical.</summary>
    public float Fov;
    /// <summary>At FastSpeed.</summary>
    public float FastFov;
    /// <summary>Farther at FastSpeed.</summary>
    public float FastDistance;
    /// <summary>m/s.</summary>
    public float FastSpeed;
    /// <summary>1/s.</summary>
    public float SpeedSmoothing;

    public static unsafe ChaseConfig Default
    {
        get
        {
            NativeChaseConfig r;
            Native.ChaseConfigDefault(&r);
            return FromNative(r);
        }
    }

    internal static unsafe ChaseConfig FromNative(in NativeChaseConfig r) => new()
    {
        Distance = r.Distance, Height = r.Height, LookHeight = r.LookHeight, LookAhead = r.LookAhead,
        TurnSmoothing = r.TurnSmoothing, HeightSmoothing = r.HeightSmoothing, FollowVelocity = r.FollowVelocity,
        Slope = r.Slope, Fov = r.Fov, FastFov = r.FastFov, FastDistance = r.FastDistance, FastSpeed = r.FastSpeed,
        SpeedSmoothing = r.SpeedSmoothing,
    };

    internal readonly unsafe NativeChaseConfig ToNative()
    {
        var r = new NativeChaseConfig
        {
            StructSize = (nuint)sizeof(NativeChaseConfig), Distance = Distance, Height = Height,
            LookHeight = LookHeight, LookAhead = LookAhead, TurnSmoothing = TurnSmoothing,
            HeightSmoothing = HeightSmoothing, FollowVelocity = FollowVelocity, Slope = Slope, Fov = Fov,
            FastFov = FastFov, FastDistance = FastDistance, FastSpeed = FastSpeed, SpeedSmoothing = SpeedSmoothing,
        };
        return r;
    }
}

/// <summary>Follows a vehicle from behind: it turns after it with some delay, and sees farther the faster it
/// goes.</summary>
public sealed unsafe class ChaseCamera : SafeHandle
{
    public ChaseCamera(ChaseConfig? config = null) : base(0, true)
    {
        var c = (config ?? ChaseConfig.Default).ToNative();
        SetHandle(Native.ChaseCameraCreate(&c));
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.ChaseCameraDestroy(handle);
        return true;
    }

    /// <summary>Follows a target that points to its local -z. dt &lt;= 0 freezes it.</summary>
    public void Update(float dt, (float X, float Y, float Z) position, (float X, float Y, float Z, float W) rotation,
        (float X, float Y, float Z) velocity)
    {
        float* p = stackalloc float[] { position.X, position.Y, position.Z };
        float* r = stackalloc float[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        float* v = stackalloc float[] { velocity.X, velocity.Y, velocity.Z };
        Native.ChaseCameraUpdate(handle, dt, p, r, v);
    }
    /// <summary>Behind the target at once.</summary>
    public void Snap((float X, float Y, float Z) position, (float X, float Y, float Z, float W) rotation)
    {
        float* p = stackalloc float[] { position.X, position.Y, position.Z };
        float* r = stackalloc float[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        Native.ChaseCameraSnap(handle, p, r);
    }
    /// <summary>Looks at the target from the front, to see what comes behind.</summary>
    public void SetLookBack(bool lookBack) => Native.ChaseCameraSetLookBack(handle, lookBack);
    public (float X, float Y, float Z) Position
    {
        get
        {
            float* o = stackalloc float[3];
            Native.ChaseCameraPosition(handle, o);
            return (o[0], o[1], o[2]);
        }
    }
    /// <summary>Column-major view matrix.</summary>
    public float[] View
    {
        get
        {
            var m = new float[16];
            fixed (float* p = m) Native.ChaseCameraView(handle, p);
            return m;
        }
    }
    /// <summary>Degrees, vertical.</summary>
    public float Fov => Native.ChaseCameraFov(handle);
    /// <summary>Sets the app's view matrix, and a perspective with its field of view; optionally an entity's
    /// Transform.</summary>
    public void Apply(App app, Entity? entity = null) => Native.ChaseCameraApply(handle, app.Raw, entity?.Value ?? Native.NullEntity);
}
