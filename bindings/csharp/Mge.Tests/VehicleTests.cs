// Forces, raycasts, vehicles and the chase camera (mirrors tests/c/test_c_vehicle.c).
using Xunit;

namespace Mge.Tests;

public class VehicleTests
{
    private const float Dt = 1f / 60f;

    private static Entity Spawn(App app, BodyDesc body, (float X, float Y, float Z) position)
    {
        var e = app.CreateEntity();
        app.SetTransform(e, Transform.Identity with { Position = position });
        PhysicsWorld.SetBody(app, e, body);
        return e;
    }

    private sealed class Drive : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            using var blocks = new BlockRegistry();
            ushort stone = blocks.Register(new BlockDesc("Stone", true, true, (1, 1, 1, 1)));
            using var voxels = new VoxelWorld(blocks, (_, y, _) => y < 0 ? stone : (ushort)0);
            using var world = new PhysicsWorld();
            ForcesAndRays(app, world, voxels);
            Car(app, world, voxels);
            Camera(app);
            Done = true;
            app.RequestStop();
            return true;
        }

        private static void ForcesAndRays(App app, PhysicsWorld world, VoxelWorld voxels)
        {
            var box = BodyDesc.Box((0.5f, 0.5f, 0.5f), 2);
            var held = Spawn(app, box, (20, 10, 0));
            var spun = Spawn(app, box, (30, 10, 0));
            for (int i = 0; i < 30; ++i)
            {
                PhysicsWorld.AddForce(app, held, (0, 56, 0));
                if (i < 5) PhysicsWorld.AddForce(app, spun, (0, 56, 0), (31, 10, 0));
                world.Step(app, Dt, voxels);
            }
            Assert.Equal(10, app.GetTransform(held)!.Value.Position.Y, 0.01f);
            Assert.True(PhysicsWorld.GetBody(app, spun)!.Value.AngularVelocity.Z > 1);

            var hit = world.Raycast(app, (20, 15, 0), (0, -2, 0), 50, voxels: voxels)!.Value;
            Assert.Equal(held, hit.Entity);
            Assert.Equal(4.5f, hit.Distance, 0.02f);
            hit = world.Raycast(app, (20, 15, 0), (0, -2, 0), 50, held, voxels)!.Value;
            Assert.Null(hit.Entity);
            Assert.Equal(15, hit.Distance, 0.001f);
            Assert.Equal(1, hit.Normal.Y, 0.001f);
            Assert.Null(world.Raycast(app, (20, 15, 0), (0, -2, 0), 50, held));
        }

        private static void Car(App app, PhysicsWorld world, VoxelWorld voxels)
        {
            var wheels = Vehicle.CarWheels(1.6f, 2.6f, -0.1f, 0.35f, VehicleDrive.Front);
            Assert.True(wheels[0].Driven && !wheels[2].Driven && wheels[2].Handbrake && wheels[1].Steering == 1);
            Assert.Equal((-0.8f, -0.1f, -1.3f), wheels[0].Attach);
            Assert.True(VehicleWheel.Default.Grip > 1);
            var desc = VehicleDesc.Default with { TopSpeed = 20 };
            Assert.True(desc.AntiLock && desc.Acceleration > 0);

            var car = Spawn(app, BodyDesc.Box((0.9f, 0.35f, 2), 1200), (0, 0.8f, 0));
            Assert.False(Vehicle.Has(app, car));
            Assert.Null(Vehicle.GetState(app, car));
            Assert.Throws<MgeException>(() => Vehicle.Set(app, car, desc));
            Assert.Throws<ArgumentException>(() => Vehicle.Set(app, car, desc, []));
            Vehicle.Set(app, car, desc, wheels);
            Vehicle.SetInput(app, car, 1);
            for (int i = 0; i < 300; ++i) world.Step(app, Dt, voxels);
            var state = Vehicle.GetState(app, car)!.Value;
            Assert.InRange(state.Speed, 17, 20.5f);
            Assert.Equal((4, 4), (state.WheelCount, state.GroundedWheels));
            var wheel = Vehicle.GetWheel(app, car, 1)!.Value;
            Assert.True(wheel is { Grounded: true, Ground: null, ContactNormal.Y: > 0.99f, Load: > 1000 });
            Assert.Equal(0.35f, wheel.Position.Y, 0.03f);
            Assert.Equal(state.Speed, wheel.Spin * 0.35f, 1f);
            Assert.Null(Vehicle.GetWheel(app, car, 4));

            // Other settings keep the wheels as they are, and on ice it can hardly brake
            Vehicle.Set(app, car, desc with { MaxSteer = 0.5f });
            Assert.Equal(4, Vehicle.GetState(app, car)!.Value.GroundedWheels);
            Vehicle.SetGrip(app, car, 0.05f);
            Vehicle.SetInput(app, car, 0, brake: 1, steer: 1);
            for (int i = 0; i < 60; ++i) world.Step(app, Dt, voxels);
            Assert.True(Vehicle.GetState(app, car)!.Value.Speed > 15);
            for (int i = 0; i < 4; ++i) Vehicle.SetGrip(app, car, 1.2f, i);
            Assert.Throws<MgeException>(() => Vehicle.SetGrip(app, car, 1, 4));
            for (int i = 0; i < 120; ++i) world.Step(app, Dt, voxels);
            Assert.Equal(0, Vehicle.GetState(app, car)!.Value.Speed, 0.1f);
            Vehicle.Remove(app, car);
            Assert.False(Vehicle.Has(app, car));
        }

        private static void Camera(App app)
        {
            using var camera = new ChaseCamera(ChaseConfig.Default with { Distance = 8 });
            var ahead = (0f, 0f, 0f, 1f);
            camera.Snap((1, 0, 2), ahead);
            Assert.Equal(10, camera.Position.Z, 0.001f);
            Assert.Equal(60, camera.Fov, 0.001f);
            for (int i = 0; i < 300; ++i) camera.Update(Dt, (1, 0, 2), ahead, (0, 0, -40));
            Assert.Equal(72, camera.Fov, 0.1f);
            Assert.Equal(16, camera.View.Length);
            var eyes = app.CreateEntity();
            camera.Apply(app, eyes);
            Assert.Equal(camera.Position, app.GetTransform(eyes)!.Value.Position);
            camera.SetLookBack(true);
            camera.Snap((1, 0, 2), ahead);
            Assert.True(camera.Position.Z < 0);
        }
    }

    [Fact]
    public void ForcesRaysACarAndItsCamera()
    {
        var game = new Drive();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), game));
        Assert.True(game.Done);
    }
}
