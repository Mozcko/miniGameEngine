"""miniGameEngine Python bindings via nanobind"""

from collections.abc import Callable, Sequence as _Sequence
import enum
from typing import Final, overload


class EngineError(RuntimeError):
    pass

class Vec2:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, x: float, y: float) -> None: ...

    @overload
    def __init__(self, arg: _Sequence, /) -> None: ...

    def __buffer__(self, flags, /):
        """
        Return a buffer object that exposes the underlying memory of the object.
        """

    def __release_buffer__(self, buffer, /):
        """
        Release the buffer object that exposes the underlying memory of the object.
        """

    @property
    def x(self) -> float: ...

    @x.setter
    def x(self, arg: float, /) -> None: ...

    @property
    def y(self) -> float: ...

    @y.setter
    def y(self, arg: float, /) -> None: ...

    def __add__(self, arg: Vec2, /) -> Vec2: ...

    def __sub__(self, arg: Vec2, /) -> Vec2: ...

    @overload
    def __mul__(self, arg: Vec2, /) -> Vec2: ...

    @overload
    def __mul__(self, arg: float, /) -> Vec2: ...

    @overload
    def __truediv__(self, arg: Vec2, /) -> Vec2: ...

    @overload
    def __truediv__(self, arg: float, /) -> Vec2: ...

    def __rmul__(self, arg: float, /) -> Vec2: ...

    def __neg__(self) -> Vec2: ...

    def __eq__(self, arg: Vec2, /) -> bool: ...

    def __getitem__(self, arg: int, /) -> float: ...

    def __setitem__(self, arg0: int, arg1: float, /) -> None: ...

    def __len__(self) -> int: ...

    def __repr__(self) -> str: ...

    def length(self) -> float: ...

    def norm(self) -> float: ...

    def length_squared(self) -> float: ...

    def normalized(self) -> Vec2: ...

    def dot(self, arg: Vec2, /) -> float: ...

class Vec3:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, x: float, y: float, z: float) -> None: ...

    @overload
    def __init__(self, arg: _Sequence, /) -> None: ...

    def __buffer__(self, flags, /):
        """
        Return a buffer object that exposes the underlying memory of the object.
        """

    def __release_buffer__(self, buffer, /):
        """
        Release the buffer object that exposes the underlying memory of the object.
        """

    @property
    def x(self) -> float: ...

    @x.setter
    def x(self, arg: float, /) -> None: ...

    @property
    def y(self) -> float: ...

    @y.setter
    def y(self, arg: float, /) -> None: ...

    @property
    def z(self) -> float: ...

    @z.setter
    def z(self, arg: float, /) -> None: ...

    def __add__(self, arg: Vec3, /) -> Vec3: ...

    def __sub__(self, arg: Vec3, /) -> Vec3: ...

    @overload
    def __mul__(self, arg: Vec3, /) -> Vec3: ...

    @overload
    def __mul__(self, arg: float, /) -> Vec3: ...

    @overload
    def __truediv__(self, arg: Vec3, /) -> Vec3: ...

    @overload
    def __truediv__(self, arg: float, /) -> Vec3: ...

    def __rmul__(self, arg: float, /) -> Vec3: ...

    def __neg__(self) -> Vec3: ...

    def __eq__(self, arg: Vec3, /) -> bool: ...

    def __getitem__(self, arg: int, /) -> float: ...

    def __setitem__(self, arg0: int, arg1: float, /) -> None: ...

    def __len__(self) -> int: ...

    def __repr__(self) -> str: ...

    def length(self) -> float: ...

    def norm(self) -> float: ...

    def length_squared(self) -> float: ...

    def normalized(self) -> Vec3: ...

    def dot(self, arg: Vec3, /) -> float: ...

    def cross(self, arg: Vec3, /) -> Vec3: ...

class Vec4:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, x: float, y: float, z: float, w: float) -> None: ...

    @overload
    def __init__(self, arg: _Sequence, /) -> None: ...

    def __buffer__(self, flags, /):
        """
        Return a buffer object that exposes the underlying memory of the object.
        """

    def __release_buffer__(self, buffer, /):
        """
        Release the buffer object that exposes the underlying memory of the object.
        """

    @property
    def x(self) -> float: ...

    @x.setter
    def x(self, arg: float, /) -> None: ...

    @property
    def y(self) -> float: ...

    @y.setter
    def y(self, arg: float, /) -> None: ...

    @property
    def z(self) -> float: ...

    @z.setter
    def z(self, arg: float, /) -> None: ...

    @property
    def w(self) -> float: ...

    @w.setter
    def w(self, arg: float, /) -> None: ...

    def __add__(self, arg: Vec4, /) -> Vec4: ...

    def __sub__(self, arg: Vec4, /) -> Vec4: ...

    @overload
    def __mul__(self, arg: Vec4, /) -> Vec4: ...

    @overload
    def __mul__(self, arg: float, /) -> Vec4: ...

    @overload
    def __truediv__(self, arg: Vec4, /) -> Vec4: ...

    @overload
    def __truediv__(self, arg: float, /) -> Vec4: ...

    def __rmul__(self, arg: float, /) -> Vec4: ...

    def __neg__(self) -> Vec4: ...

    def __eq__(self, arg: Vec4, /) -> bool: ...

    def __getitem__(self, arg: int, /) -> float: ...

    def __setitem__(self, arg0: int, arg1: float, /) -> None: ...

    def __len__(self) -> int: ...

    def __repr__(self) -> str: ...

    def length(self) -> float: ...

    def norm(self) -> float: ...

    def normalized(self) -> Vec4: ...

    def dot(self, arg: Vec4, /) -> float: ...

class Quat:
    @overload
    def __init__(self, x: float = 0.0, y: float = 0.0, z: float = 0.0, w: float = 1.0) -> None: ...

    @overload
    def __init__(self, arg: _Sequence, /) -> None: ...

    def __buffer__(self, flags, /):
        """
        Return a buffer object that exposes the underlying memory of the object.
        """

    def __release_buffer__(self, buffer, /):
        """
        Release the buffer object that exposes the underlying memory of the object.
        """

    @property
    def x(self) -> float: ...

    @x.setter
    def x(self, arg: float, /) -> None: ...

    @property
    def y(self) -> float: ...

    @y.setter
    def y(self, arg: float, /) -> None: ...

    @property
    def z(self) -> float: ...

    @z.setter
    def z(self, arg: float, /) -> None: ...

    @property
    def w(self) -> float: ...

    @w.setter
    def w(self, arg: float, /) -> None: ...

    @staticmethod
    def identity() -> Quat: ...

    @staticmethod
    def from_axis_angle(arg0: Vec3, arg1: float, /) -> Quat: ...

    @staticmethod
    def angle_axis(arg0: float, arg1: Vec3, /) -> Quat: ...

    @staticmethod
    def from_euler(arg0: float, arg1: float, arg2: float, /) -> Quat: ...

    @overload
    def __mul__(self, arg: Quat, /) -> Quat: ...

    @overload
    def __mul__(self, arg: Vec3, /) -> Vec3: ...

    def __eq__(self, arg: Quat, /) -> bool: ...

    def __getitem__(self, arg: int, /) -> float: ...

    def __len__(self) -> int: ...

    def __repr__(self) -> str: ...

    def length(self) -> float: ...

    def norm(self) -> float: ...

    def normalized(self) -> Quat: ...

    def inverse(self) -> Quat: ...

    def conjugate(self) -> Quat: ...

    def to_euler(self) -> Vec3: ...

class Mat4:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, arg: _Sequence, /) -> None: ...

    def __buffer__(self, flags, /):
        """
        Return a buffer object that exposes the underlying memory of the object.
        """

    def __release_buffer__(self, buffer, /):
        """
        Release the buffer object that exposes the underlying memory of the object.
        """

    @staticmethod
    def identity() -> Mat4: ...

    @staticmethod
    def translate(arg: Vec3, /) -> Mat4: ...

    @staticmethod
    def translation(arg: Vec3, /) -> Mat4: ...

    @staticmethod
    def scale(arg: Vec3, /) -> Mat4: ...

    @staticmethod
    def scaling(arg: Vec3, /) -> Mat4: ...

    @staticmethod
    def rotate(arg0: float, arg1: Vec3, /) -> Mat4: ...

    @staticmethod
    def rotation(arg0: float, arg1: Vec3, /) -> Mat4: ...

    @staticmethod
    def perspective(arg0: float, arg1: float, arg2: float, arg3: float, /) -> Mat4: ...

    @staticmethod
    def look_at(arg0: Vec3, arg1: Vec3, arg2: Vec3, /) -> Mat4: ...

    @overload
    def __mul__(self, arg: Mat4, /) -> Mat4: ...

    @overload
    def __mul__(self, arg: Vec4, /) -> Vec4: ...

    @overload
    def __matmul__(self, arg: Mat4, /) -> Mat4: ...

    @overload
    def __matmul__(self, arg: Vec4, /) -> Vec4: ...

    def __eq__(self, arg: Mat4, /) -> bool: ...

    def __getitem__(self, arg: object, /) -> float: ...

    def __repr__(self) -> str: ...

    def inverse(self) -> Mat4: ...

    def transpose(self) -> Mat4: ...

class BodyShape(enum.Enum):
    BOX = 0

    SPHERE = 1

    CAPSULE = 2

    MESH = 3

class CollisionMesh:
    """Triangles that bodies collide with, in the space of their body"""

    def __init__(self, positions: _Sequence[Vec3], indices: _Sequence[int]) -> None: ...

    @property
    def triangle_count(self) -> int: ...

class RigidBody:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, velocity: Vec3 = ..., mass: float = 1.0, restitution: float = 0.0, gravity_scale: float = 1.0, use_gravity: bool = True, is_kinematic: bool = False) -> None: ...

    @property
    def velocity(self) -> Vec3: ...

    @velocity.setter
    def velocity(self, arg: Vec3, /) -> None: ...

    @property
    def mass(self) -> float: ...

    @mass.setter
    def mass(self, arg: float, /) -> None: ...

    @property
    def restitution(self) -> float: ...

    @restitution.setter
    def restitution(self, arg: float, /) -> None: ...

    @property
    def gravity_scale(self) -> float: ...

    @gravity_scale.setter
    def gravity_scale(self, arg: float, /) -> None: ...

    @property
    def use_gravity(self) -> bool: ...

    @use_gravity.setter
    def use_gravity(self, arg: bool, /) -> None: ...

    @property
    def is_kinematic(self) -> bool: ...

    @is_kinematic.setter
    def is_kinematic(self, arg: bool, /) -> None: ...

    @property
    def friction(self) -> float: ...

    @friction.setter
    def friction(self, arg: float, /) -> None: ...

    @property
    def linear_damping(self) -> float: ...

    @linear_damping.setter
    def linear_damping(self, arg: float, /) -> None: ...

    @property
    def grounded(self) -> bool: ...

    @property
    def shape(self) -> BodyShape: ...

    @shape.setter
    def shape(self, arg: BodyShape, /) -> None: ...

    @property
    def half_extents(self) -> Vec3:
        """Box"""

    @half_extents.setter
    def half_extents(self, arg: Vec3, /) -> None: ...

    @property
    def radius(self) -> float:
        """Sphere and capsule"""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def height(self) -> float:
        """Capsule, with both caps"""

    @height.setter
    def height(self, arg: float, /) -> None: ...

    @property
    def mesh(self) -> CollisionMesh | None: ...

    @mesh.setter
    def mesh(self, mesh: CollisionMesh | None) -> None: ...

    @property
    def rotates(self) -> bool:
        """
        Turned by contacts and impulses (the factories set it); False = always axis-aligned
        """

    @rotates.setter
    def rotates(self, arg: bool, /) -> None: ...

    @property
    def angular_damping(self) -> float: ...

    @angular_damping.setter
    def angular_damping(self, arg: float, /) -> None: ...

    @property
    def angular_velocity(self) -> Vec3:
        """rad/s around the world's axes"""

    @angular_velocity.setter
    def angular_velocity(self, arg: Vec3, /) -> None: ...

    @property
    def can_sleep(self) -> bool: ...

    @can_sleep.setter
    def can_sleep(self, arg: bool, /) -> None: ...

    @property
    def sleeping(self) -> bool:
        """At rest: it costs nothing until it is disturbed"""

    def wake(self) -> None:
        """
        Only after changes that aren't of the velocity or the Transform, such as gravity_scale
        """

    @staticmethod
    def box(half_extents: Vec3, mass: float = 1.0) -> RigidBody:
        """
        A box that rotates (mass 0 = static, or a platform when it has a velocity).
        """

    @staticmethod
    def sphere(radius: float, mass: float = 1.0) -> RigidBody: ...

    @staticmethod
    def capsule(radius: float, height: float, mass: float = 1.0) -> RigidBody:
        """Along local y; `height` includes both caps."""

    @staticmethod
    def static_mesh(mesh: CollisionMesh) -> RigidBody:
        """Level geometry: it never moves."""

    def apply_impulse(self, impulse: Vec3, point: Vec3 | None = None, transform: Transform | None = None) -> None:
        """
        In kg·m/s, through the center or, with the body's transform, at a point of the world.
        """

    def add_force(self, force: Vec3, point: Vec3 | None = None, transform: Transform | None = None) -> None:
        """
        In N, over the next step only: call it before each one. Through the center or, with the body's transform, at a point of the world.
        """

    def __repr__(self) -> str: ...

class JointType(enum.Enum):
    FIXED = 0

    HINGE = 1
    """Around axis through anchor; limits in radians."""

    SLIDER = 2
    """Along axis; limits in metres."""

    BALL = 3
    """At anchor."""

    DISTANCE = 4
    """
    Between anchor (on a) and anchor_b (on b); limits in metres, by default the distance now.
    """

    CONE = 5
    """
    A ball that leans up to cone_angle from axis; the limits are of its twist.
    """

class JointDesc:
    def __init__(self, type: JointType = JointType.FIXED, anchor: Vec3 = ..., axis: Vec3 | None = None, anchor_b: Vec3 = ..., min_limit: float | None = None, max_limit: float | None = None, motor: bool = False, motor_speed: float = 0.0, max_motor_force: float = 10000.0, break_force: float = 0.0, cone_angle: float = 0.785398006439209, frequency: float = 0.0, damping: float = 0.0, collide_connected: bool = False) -> None:
        """Anchors and axes are in world space."""

    @property
    def type(self) -> JointType: ...

    @type.setter
    def type(self, arg: JointType, /) -> None: ...

    @property
    def anchor(self) -> Vec3: ...

    @anchor.setter
    def anchor(self, arg: Vec3, /) -> None: ...

    @property
    def axis(self) -> Vec3 | None:
        """None = the default of the type."""

    @axis.setter
    def axis(self, arg: Vec3 | None, /) -> None: ...

    @property
    def anchor_b(self) -> Vec3: ...

    @anchor_b.setter
    def anchor_b(self, arg: Vec3, /) -> None: ...

    @property
    def min_limit(self) -> float | None:
        """None = the default of the type."""

    @min_limit.setter
    def min_limit(self, arg: float | None, /) -> None: ...

    @property
    def max_limit(self) -> float | None:
        """None = the default of the type."""

    @max_limit.setter
    def max_limit(self, arg: float | None, /) -> None: ...

    @property
    def motor(self) -> bool:
        """Hinge, slider."""

    @motor.setter
    def motor(self, arg: bool, /) -> None: ...

    @property
    def motor_speed(self) -> float:
        """rad/s or m/s."""

    @motor_speed.setter
    def motor_speed(self, arg: float, /) -> None: ...

    @property
    def max_motor_force(self) -> float:
        """N·m or N."""

    @max_motor_force.setter
    def max_motor_force(self, arg: float, /) -> None: ...

    @property
    def break_force(self) -> float:
        """N; 0 = unbreakable."""

    @break_force.setter
    def break_force(self, arg: float, /) -> None: ...

    @property
    def cone_angle(self) -> float:
        """Radians."""

    @cone_angle.setter
    def cone_angle(self, arg: float, /) -> None: ...

    @property
    def frequency(self) -> float:
        """Distance, in Hz: above 0 it is a spring."""

    @frequency.setter
    def frequency(self, arg: float, /) -> None: ...

    @property
    def damping(self) -> float:
        """Distance: 0 to 1."""

    @damping.setter
    def damping(self, arg: float, /) -> None: ...

    @property
    def collide_connected(self) -> bool:
        """Whether the two bodies also collide with each other."""

    @collide_connected.setter
    def collide_connected(self, arg: bool, /) -> None: ...

class BodyRaycastHit:
    @property
    def entity(self) -> Entity | None:
        """None = the voxels."""

    @property
    def point(self) -> Vec3: ...

    @property
    def normal(self) -> Vec3: ...

    @property
    def distance(self) -> float:
        """0 if the ray starts inside."""

class PhysicsWorld:
    """
    Moves the entities with a RigidBody and a Transform. Step it from the Fixed phase; headless and deterministic.
    """

    def __init__(self, gravity: Vec3 = ..., substeps: int = 4) -> None: ...

    @property
    def gravity(self) -> Vec3: ...

    @gravity.setter
    def gravity(self, arg: Vec3, /) -> None: ...

    @property
    def substeps(self) -> int:
        """For bodies that rotate: more for taller stacks and faster spins"""

    @substeps.setter
    def substeps(self, arg: int, /) -> None: ...

    @property
    def sleep_velocity(self) -> float:
        """
        Bodies that rotate and for sleep_delay seconds go nowhere faster than this sleep. 0 = never.
        """

    @sleep_velocity.setter
    def sleep_velocity(self, arg: float, /) -> None: ...

    @property
    def sleep_delay(self) -> float: ...

    @sleep_delay.setter
    def sleep_delay(self, arg: float, /) -> None: ...

    @property
    def sleeping_count(self) -> int: ...

    @property
    def wind(self) -> Vec3:
        """
        Speed of the air in m/s, which moves soft bodies. Change it a bit all the time to have gusts.
        """

    @wind.setter
    def wind(self, arg: Vec3, /) -> None: ...

    @property
    def soft_substeps(self) -> int:
        """For soft bodies: more for longer ropes and larger cloths."""

    @soft_substeps.setter
    def soft_substeps(self, arg: int, /) -> None: ...

    def add_joint(self, world: object, a: Entity, b: Entity | None, desc: JointDesc) -> int:
        """
        Holds a and b together where they are now, or a to the world if b is None. Returns the joint, an int.
        """

    def remove_joint(self, arg: int, /) -> None: ...

    def joint_exists(self, arg: int, /) -> bool:
        """False once it was removed, broke or lost one of its bodies."""

    def set_motor(self, joint: int, enabled: bool, speed: float = 0.0) -> None:
        """rad/s or m/s"""

    def joint_position(self, arg: int, /) -> float:
        """
        Hinge angle (radians) or slider position (metres) since creation; 0 for other joints.
        """

    @property
    def joint_count(self) -> int: ...

    @property
    def broken_joints(self) -> list[int]:
        """Those that broke in the last step."""

    def shift_origin(self, shift: Vec3) -> None:
        """
        After a rebase of a floating origin: moves what holds bodies to the world.
        """

    def raycast(self, world: object, origin: Vec3, direction: Vec3, max_distance: float, ignore: Entity | None = None, voxels: object | None = None) -> BodyRaycastHit | None:
        """
        The first body, or solid block of `voxels`, that the ray meets. It goes through the entity `ignore`, such as the one it comes from.
        """

    def step(self, world: object, dt: float, voxels: object | None = None) -> None:
        """Bodies also collide with the solid blocks of `voxels` (a VoxelWorld)."""

class Shape2D(enum.Enum):
    BOX = 0

    CIRCLE = 1

    CAPSULE = 2

    POLYGON = 3

class Collider2D:
    """
    A shape in the xy plane of its Transform, y down. A solid one without a RigidBody2D blocks bodies.
    """

    def __init__(self) -> None:
        """A box of 1 × 1 that doesn't rotate."""

    @staticmethod
    def box(half_extents: Vec2, rotates: bool = True, is_trigger: bool = False) -> Collider2D: ...

    @staticmethod
    def circle(radius: float, rotates: bool = True, is_trigger: bool = False) -> Collider2D: ...

    @staticmethod
    def capsule(radius: float, height: float, rotates: bool = True, is_trigger: bool = False) -> Collider2D:
        """Along local y; `height` includes both caps."""

    @staticmethod
    def polygon(corners: _Sequence[Vec2], rotates: bool = True, is_trigger: bool = False) -> Collider2D:
        """The convex hull of the points, with 3 to 8 corners."""

    @property
    def shape(self) -> Shape2D: ...

    @property
    def offset(self) -> Vec2:
        """From the Transform; it turns with it."""

    @offset.setter
    def offset(self, arg: Vec2, /) -> None: ...

    @property
    def half_extents(self) -> Vec2:
        """Box"""

    @half_extents.setter
    def half_extents(self, arg: Vec2, /) -> None: ...

    @property
    def radius(self) -> float:
        """Circle and capsule"""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def height(self) -> float:
        """Capsule, with both caps"""

    @height.setter
    def height(self, arg: float, /) -> None: ...

    @property
    def corners(self) -> list[Vec2]:
        """Polygon"""

    @property
    def layer(self) -> int:
        """Bits: the layers it is on."""

    @layer.setter
    def layer(self, arg: int, /) -> None: ...

    @property
    def mask(self) -> int:
        """Bits: the layers it interacts with."""

    @mask.setter
    def mask(self, arg: int, /) -> None: ...

    @property
    def is_trigger(self) -> bool:
        """Stops nothing: see PhysicsWorld2D.trigger_events."""

    @is_trigger.setter
    def is_trigger(self, arg: bool, /) -> None: ...

    @property
    def one_way(self) -> bool:
        """Box: it only stops what comes from above."""

    @one_way.setter
    def one_way(self, arg: bool, /) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def rotates(self) -> bool:
        """Turned by contacts and by the Transform; False = always straight."""

    @rotates.setter
    def rotates(self, arg: bool, /) -> None: ...

class RigidBody2D:
    """Makes PhysicsWorld2D move an entity with a Collider2D."""

    def __init__(self, mass: float = 1.0, velocity: Vec2 = ..., angular_velocity: float = 0.0, friction: float = 0.5, restitution: float = 0.0, gravity_scale: float = 1.0, linear_damping: float = 0.0, angular_damping: float = 0.0, can_sleep: bool = True) -> None: ...

    @property
    def mass(self) -> float:
        """
        0 = nothing moves it but the game, through its Transform, and it pushes what is on it.
        """

    @mass.setter
    def mass(self, arg: float, /) -> None: ...

    @property
    def velocity(self) -> Vec2:
        """Of the center of mass."""

    @velocity.setter
    def velocity(self, arg: Vec2, /) -> None: ...

    @property
    def angular_velocity(self) -> float:
        """rad/s, clockwise on screen."""

    @angular_velocity.setter
    def angular_velocity(self, arg: float, /) -> None: ...

    @property
    def friction(self) -> float: ...

    @friction.setter
    def friction(self, arg: float, /) -> None: ...

    @property
    def restitution(self) -> float: ...

    @restitution.setter
    def restitution(self, arg: float, /) -> None: ...

    @property
    def gravity_scale(self) -> float: ...

    @gravity_scale.setter
    def gravity_scale(self, arg: float, /) -> None: ...

    @property
    def linear_damping(self) -> float: ...

    @linear_damping.setter
    def linear_damping(self, arg: float, /) -> None: ...

    @property
    def angular_damping(self) -> float: ...

    @angular_damping.setter
    def angular_damping(self, arg: float, /) -> None: ...

    @property
    def grounded(self) -> bool:
        """Resting on something after the last step."""

    @property
    def can_sleep(self) -> bool: ...

    @can_sleep.setter
    def can_sleep(self, arg: bool, /) -> None: ...

    @property
    def sleeping(self) -> bool:
        """At rest: it costs nothing until it is disturbed."""

    def wake(self) -> None:
        """
        Only after changes that aren't of the velocity or the Transform, such as gravity_scale.
        """

    def apply_impulse(self, impulse: Vec2, point: Vec2 | None = None, collider: Collider2D | None = None, transform: Transform | None = None) -> None:
        """
        In mass × speed, through the center or, with the body's collider and transform, at a point of the world.
        """

    def __repr__(self) -> str: ...

class Joint2DType(enum.Enum):
    WELD = 0

    REVOLUTE = 1
    """Around anchor; limits in radians."""

    DISTANCE = 2
    """
    Between anchor (on a) and anchor_b (on b); by default the distance now.
    """

class Joint2DDesc:
    def __init__(self, type: Joint2DType = Joint2DType.WELD, anchor: Vec2 = ..., anchor_b: Vec2 = ..., min_limit: float | None = None, max_limit: float | None = None, motor: bool = False, motor_speed: float = 0.0, max_motor_torque: float = 1000000.0, break_force: float = 0.0, frequency: float = 0.0, damping: float = 0.0, collide_connected: bool = False) -> None:
        """Anchors are in world space."""

    @property
    def type(self) -> Joint2DType: ...

    @type.setter
    def type(self, arg: Joint2DType, /) -> None: ...

    @property
    def anchor(self) -> Vec2: ...

    @anchor.setter
    def anchor(self, arg: Vec2, /) -> None: ...

    @property
    def anchor_b(self) -> Vec2: ...

    @anchor_b.setter
    def anchor_b(self, arg: Vec2, /) -> None: ...

    @property
    def min_limit(self) -> float | None:
        """None = the default of the type."""

    @min_limit.setter
    def min_limit(self, arg: float | None, /) -> None: ...

    @property
    def max_limit(self) -> float | None:
        """None = the default of the type."""

    @max_limit.setter
    def max_limit(self, arg: float | None, /) -> None: ...

    @property
    def motor(self) -> bool:
        """Revolute."""

    @motor.setter
    def motor(self, arg: bool, /) -> None: ...

    @property
    def motor_speed(self) -> float:
        """rad/s."""

    @motor_speed.setter
    def motor_speed(self, arg: float, /) -> None: ...

    @property
    def max_motor_torque(self) -> float: ...

    @max_motor_torque.setter
    def max_motor_torque(self, arg: float, /) -> None: ...

    @property
    def break_force(self) -> float:
        """0 = unbreakable."""

    @break_force.setter
    def break_force(self, arg: float, /) -> None: ...

    @property
    def frequency(self) -> float:
        """Distance, in Hz: above 0 it is a spring."""

    @frequency.setter
    def frequency(self, arg: float, /) -> None: ...

    @property
    def damping(self) -> float:
        """Distance: 0 to 1."""

    @damping.setter
    def damping(self, arg: float, /) -> None: ...

    @property
    def collide_connected(self) -> bool:
        """Whether the two bodies also collide with each other."""

    @collide_connected.setter
    def collide_connected(self, arg: bool, /) -> None: ...

class Tile2D(enum.Enum):
    """
    Up and down: towards the right. The low and high ones are half as steep: two tiles each.
    """

    EMPTY = 0

    SOLID = 1

    ONE_WAY = 2
    """It only stops what comes from above."""

    SLOPE_UP = 3

    SLOPE_DOWN = 4

    SLOPE_UP_LOW = 5

    SLOPE_UP_HIGH = 6

    SLOPE_DOWN_HIGH = 7

    SLOPE_DOWN_LOW = 8

class RaycastHit2D:
    @property
    def entity(self) -> Entity | None:
        """None: a tile."""

    @property
    def point(self) -> Vec2: ...

    @property
    def normal(self) -> Vec2: ...

    @property
    def distance(self) -> float: ...

class TriggerEvent2D:
    @property
    def trigger(self) -> Entity: ...

    @property
    def other(self) -> Entity: ...

    @property
    def entered(self) -> bool:
        """False: it left."""

class PhysicsWorld2D:
    """
    Moves the entities with a RigidBody2D, a Collider2D and a Transform. Step it from the Fixed phase; headless and deterministic.
    """

    def __init__(self, gravity: Vec2 = ..., substeps: int = 4, unit: float = 1.0) -> None: ...

    @property
    def gravity(self) -> Vec2: ...

    @gravity.setter
    def gravity(self, arg: Vec2, /) -> None: ...

    @property
    def substeps(self) -> int:
        """More for tall stacks and heavy loads on chains."""

    @substeps.setter
    def substeps(self, arg: int, /) -> None: ...

    @property
    def unit(self) -> float:
        """Size of a common body: 32 or so if the world is in pixels."""

    @unit.setter
    def unit(self, arg: float, /) -> None: ...

    @property
    def sleep_velocity(self) -> float:
        """
        Bodies that for sleep_delay seconds go nowhere faster than this sleep. 0 = never.
        """

    @sleep_velocity.setter
    def sleep_velocity(self, arg: float, /) -> None: ...

    @property
    def sleep_delay(self) -> float: ...

    @sleep_delay.setter
    def sleep_delay(self, arg: float, /) -> None: ...

    @property
    def sleeping_count(self) -> int: ...

    def set_tiles(self, rows: _Sequence[_Sequence[Tile2D]], tile_size: Vec2 = ...) -> None:
        """
        Ground, as rows from the top. The first tile covers from the origin to tile_size; there is nothing around them. [] removes them.
        """

    def step(self, world: object, dt: float) -> None: ...

    def raycast(self, origin: Vec2, direction: Vec2, max_distance: float, mask: int = 4294967295) -> RaycastHit2D | None:
        """The nearest solid shape or tile, where they were after the last step."""

    @property
    def trigger_events(self) -> list[TriggerEvent2D]:
        """What entered or left a trigger in the last step."""

    def add_joint(self, world: object, a: Entity, b: Entity | None, desc: Joint2DDesc) -> int:
        """
        Holds a and b together where they are now, or a to the world if b is None. Returns the joint, an int.
        """

    def remove_joint(self, arg: int, /) -> None: ...

    def joint_exists(self, arg: int, /) -> bool:
        """False once it was removed, broke or lost one of its bodies."""

    def set_motor(self, joint: int, enabled: bool, speed: float = 0.0) -> None:
        """rad/s"""

    def joint_angle(self, arg: int, /) -> float:
        """
        Radians that a revolute joint has turned since creation; 0 for the others.
        """

    @property
    def joint_count(self) -> int: ...

    @property
    def broken_joints(self) -> list[int]:
        """Those that broke in the last step."""

class VehicleWheel:
    def __init__(self) -> None: ...

    @property
    def attach(self) -> Vec3:
        """
        Where its center is with the spring fully compressed, in the space of the body (-z is forward).
        """

    @attach.setter
    def attach(self, arg: Vec3, /) -> None: ...

    @property
    def radius(self) -> float: ...

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def suspension_length(self) -> float:
        """Travel of the center below attach."""

    @suspension_length.setter
    def suspension_length(self, arg: float, /) -> None: ...

    @property
    def steering(self) -> float:
        """Share of the steering angle: 1 = front wheels, -0.3 = rear."""

    @steering.setter
    def steering(self, arg: float, /) -> None: ...

    @property
    def driven(self) -> bool:
        """The engine moves it."""

    @driven.setter
    def driven(self, arg: bool, /) -> None: ...

    @property
    def handbrake(self) -> bool:
        """The handbrake locks it."""

    @handbrake.setter
    def handbrake(self, arg: bool, /) -> None: ...

    @property
    def grip(self) -> float:
        """Force that it stands, in times its load."""

    @grip.setter
    def grip(self, arg: float, /) -> None: ...

    @property
    def grounded(self) -> bool: ...

    @property
    def ground(self) -> Entity | None:
        """The body under it; None = voxels, or nothing."""

    @property
    def contact_point(self) -> Vec3: ...

    @property
    def contact_normal(self) -> Vec3: ...

    @property
    def length(self) -> float:
        """Of the spring."""

    @property
    def steer_angle(self) -> float:
        """Radians, right is positive."""

    @property
    def spin(self) -> float:
        """rad/s, forward is positive."""

    @property
    def load(self) -> float:
        """N."""

    @property
    def skid(self) -> float:
        """m/s at which the tire slides: marks, smoke, sound."""

class VehicleDrive(enum.Enum):
    REAR = 0

    FRONT = 1

    ALL = 2

class Vehicle:
    """
    Component next to a Transform and a RigidBody that rotates: PhysicsWorld.step drives it.
    """

    def __init__(self) -> None: ...

    @staticmethod
    def car(track: float, wheelbase: float, height: float, wheel_radius: float, drive: VehicleDrive = VehicleDrive.REAR) -> Vehicle:
        """
        Four wheels: track between left and right, wheelbase between front and rear, attached at height over the center of the body. Front left, front right, rear left, rear right; the front ones steer.
        """

    @property
    def wheels(self) -> list[VehicleWheel]:
        """
        Copies of them: to change one, assign the list again. While it drives, see set_grip.
        """

    @wheels.setter
    def wheels(self, arg: _Sequence[VehicleWheel], /) -> None: ...

    def set_grip(self, grip: float, wheel: int | None = None) -> None:
        """What a wheel (None = all) drives on: 1.2 asphalt, 0.6 grass, 0.15 ice."""

    def wheel_pose(self, wheel: int, transform: Transform) -> Transform:
        """
        Where a wheel is in the world for a body at transform: it turns around its local x axis.
        """

    @property
    def throttle(self) -> float:
        """-1..1; against the movement it brakes first."""

    @throttle.setter
    def throttle(self, arg: float, /) -> None: ...

    @property
    def brake(self) -> float:
        """0..1."""

    @brake.setter
    def brake(self, arg: float, /) -> None: ...

    @property
    def steer(self) -> float:
        """-1..1, right is positive."""

    @steer.setter
    def steer(self, arg: float, /) -> None: ...

    @property
    def handbrake(self) -> float:
        """0..1."""

    @handbrake.setter
    def handbrake(self, arg: float, /) -> None: ...

    @property
    def acceleration(self) -> float:
        """m/s² from standstill; less and less up to top_speed."""

    @acceleration.setter
    def acceleration(self, arg: float, /) -> None: ...

    @property
    def top_speed(self) -> float:
        """m/s."""

    @top_speed.setter
    def top_speed(self, arg: float, /) -> None: ...

    @property
    def reverse_speed(self) -> float:
        """m/s."""

    @reverse_speed.setter
    def reverse_speed(self, arg: float, /) -> None: ...

    @property
    def braking(self) -> float:
        """m/s²."""

    @braking.setter
    def braking(self, arg: float, /) -> None: ...

    @property
    def coasting(self) -> float:
        """m/s² that it loses without throttle."""

    @coasting.setter
    def coasting(self, arg: float, /) -> None: ...

    @property
    def traction_control(self) -> bool:
        """The engine doesn't make the wheels slide."""

    @traction_control.setter
    def traction_control(self, arg: bool, /) -> None: ...

    @property
    def anti_lock(self) -> bool:
        """Neither do the brakes."""

    @anti_lock.setter
    def anti_lock(self, arg: bool, /) -> None: ...

    @property
    def auto_hold(self) -> bool:
        """Without throttle, it brakes when it's almost stopped."""

    @auto_hold.setter
    def auto_hold(self, arg: bool, /) -> None: ...

    @property
    def max_steer(self) -> float:
        """Radians."""

    @max_steer.setter
    def max_steer(self, arg: float, /) -> None: ...

    @property
    def steer_speed(self) -> float:
        """Radians per second."""

    @steer_speed.setter
    def steer_speed(self, arg: float, /) -> None: ...

    @property
    def steer_assist(self) -> bool:
        """At speed, turns the wheels no more than the grip can use."""

    @steer_assist.setter
    def steer_assist(self, arg: bool, /) -> None: ...

    @property
    def suspension_frequency(self) -> float:
        """Hz: 1.5 is soft, 4 hard."""

    @suspension_frequency.setter
    def suspension_frequency(self, arg: float, /) -> None: ...

    @property
    def suspension_damping(self) -> float:
        """1 = doesn't bounce."""

    @suspension_damping.setter
    def suspension_damping(self, arg: float, /) -> None: ...

    @property
    def peak_slip(self) -> float:
        """More = lazier tires."""

    @peak_slip.setter
    def peak_slip(self, arg: float, /) -> None: ...

    @property
    def slide_grip(self) -> float:
        """Share of the grip left when a tire slides: less = drifts more."""

    @slide_grip.setter
    def slide_grip(self, arg: float, /) -> None: ...

    @property
    def stability(self) -> float:
        """0 = may tip over, 1 = never."""

    @stability.setter
    def stability(self, arg: float, /) -> None: ...

    @property
    def downforce(self) -> float:
        """Extra weight at top speed, in times its own."""

    @downforce.setter
    def downforce(self, arg: float, /) -> None: ...

    @property
    def speed(self) -> float:
        """m/s forward."""

    @property
    def grounded_wheels(self) -> int: ...

class SoftBody:
    """
    Component: a rope, or a cloth, that PhysicsWorld.step moves. A grid of particles in world space, one row for a rope, so its entity needs no Transform. It collides with voxels, rigid bodies and characters but doesn't push them.
    """

    @staticmethod
    def rope(start: Vec3, end: Vec3, particles: int, length: float = 0.0, radius: float = 0.029999999329447746, mass: float = 1.0) -> SoftBody:
        """
        length 0 = the distance between its ends; if longer it hangs down. It needs pins to stay up.
        """

    @staticmethod
    def cloth(corner: Vec3, right: Vec3, down: Vec3, columns: int, rows: int, mass: float = 1.0) -> SoftBody:
        """
        A rectangle from its corner (0, 0) along right, with `columns` particles, and along down.
        """

    @property
    def columns(self) -> int: ...

    @property
    def rows(self) -> int:
        """1 = a rope."""

    def particle(self, column: int, row: int = 0) -> int:
        """Its index: row * columns + column."""

    def pin(self, particle: int, world: object | None = None, entity: Entity | None = None) -> None:
        """
        Holds a particle where it is now: to an entity with a Transform, that it follows, or to the world.
        """

    def unpin(self, particle: int) -> None: ...

    def pinned(self, particle: int) -> bool: ...

    def wake(self) -> None: ...

    def shift(self, offset: Vec3) -> None:
        """All of it at once, with its pins to the world: teleports."""

    @property
    def positions(self) -> list[Vec3]:
        """A copy: to move particles, assign the list again."""

    @positions.setter
    def positions(self, arg: _Sequence[Vec3], /) -> None: ...

    @property
    def radius(self) -> float:
        """Half the thickness."""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def mass(self) -> float:
        """kg, of the whole."""

    @mass.setter
    def mass(self, arg: float, /) -> None: ...

    @property
    def friction(self) -> float: ...

    @friction.setter
    def friction(self, arg: float, /) -> None: ...

    @property
    def gravity_scale(self) -> float: ...

    @gravity_scale.setter
    def gravity_scale(self, arg: float, /) -> None: ...

    @property
    def damping(self) -> float:
        """Speed that it loses, 1/s."""

    @damping.setter
    def damping(self, arg: float, /) -> None: ...

    @property
    def drag(self) -> float:
        """How much air slows it down and PhysicsWorld.wind pushes it."""

    @drag.setter
    def drag(self, arg: float, /) -> None: ...

    @property
    def stretch(self) -> float:
        """Rope: share that it gets longer per N. Cloth: per N on each metre."""

    @stretch.setter
    def stretch(self, arg: float, /) -> None: ...

    @property
    def shear(self) -> float:
        """
        Cloth: how much its squares give into rhombs, m/N. More = softer folds.
        """

    @shear.setter
    def shear(self, arg: float, /) -> None: ...

    @property
    def stiffness(self) -> float:
        """Against bending. Rope: N·m² (1 = a hose), cloth: N·m (0.01 = canvas)."""

    @stiffness.setter
    def stiffness(self, arg: float, /) -> None: ...

    @property
    def can_sleep(self) -> bool: ...

    @can_sleep.setter
    def can_sleep(self, arg: bool, /) -> None: ...

    @property
    def sleeping(self) -> bool: ...

class ModifierOp(enum.Enum):
    """
    A value is (base + every ADD) * (1 + every PERCENT) * each MULTIPLY; an OVERRIDE replaces all of that; then come the limits.
    """

    ADD = 0

    PERCENT = 1
    """0.2 = +20 %. Two of them make +40 %."""

    MULTIPLY = 2

    OVERRIDE = 3
    """
    The one with the highest priority wins, and of those the last one added.
    """

class Attribute:
    """See Attributes.attributes."""

    @property
    def name(self) -> str: ...

    @property
    def base(self) -> float: ...

    @property
    def min(self) -> float:
        """-inf = none."""

    @property
    def max(self) -> float:
        """inf = none."""

    @property
    def max_from(self) -> str:
        """The value of this other attribute is also a maximum. "" = none."""

class AttributeModifier:
    """See Attributes.modifiers."""

    @property
    def id(self) -> int: ...

    @property
    def attribute(self) -> str: ...

    @property
    def op(self) -> ModifierOp: ...

    @property
    def value(self) -> float: ...

    @property
    def duration(self) -> float:
        """Seconds. 0 = until it is removed."""

    @property
    def remaining(self) -> float:
        """Seconds."""

    @property
    def source(self) -> str: ...

    @property
    def priority(self) -> int: ...

class Attributes:
    """
    Component: health, strength, speed... as numbers with a name, and what changes them for a while or until it is taken off. The application takes time off the modifiers in each fixed step, before on_fixed_update; without one, call update.
    """

    def __init__(self) -> None: ...

    def define(self, name: str, base: float = 0.0, min: float | None = None, max: float | None = None, max_from: str = '') -> None:
        """
        Adds an attribute, or replaces the one of that name. max_from: the value of that other attribute is also a maximum.
        """

    def remove(self, name: str) -> bool: ...

    def __contains__(self, name: str) -> bool: ...

    def __len__(self) -> int: ...

    def __getitem__(self, name: str) -> float:
        """Its value, with the modifiers."""

    def value(self, name: str, missing: float = 0.0) -> float:
        """With the modifiers; `missing` if there is no such attribute."""

    def base(self, name: str) -> float:
        """Without the modifiers."""

    def set_base(self, name: str, base: float) -> None:
        """The base stays within the limits."""

    def change(self, name: str, by: float) -> float:
        """
        Damage, healing, experience... Moves the base, and returns how much of `by` there was room for.
        """

    def add_modifier(self, attribute: str, op: ModifierOp, value: float, duration: float = 0.0, source: str = '', priority: int = 0) -> int:
        """
        Returns its id. The attribute may be one that is defined later, or never. duration in seconds, 0 = until it is removed. source = what it comes from, to remove all of its modifiers at once. priority: between overrides.
        """

    def remove_modifier(self, id: int) -> bool: ...

    def remove_modifiers(self, source: str) -> int:
        """Returns how many came from that source."""

    def update_modifier(self, id: int, value: float, remaining: float) -> bool:
        """
        Its value, and how long it still lasts (0 = until it is removed). False if there is no such modifier.
        """

    def update(self, dt: float) -> None:
        """Time goes by."""

    @property
    def attributes(self) -> list[Attribute]:
        """As defined."""

    @property
    def modifiers(self) -> list[AttributeModifier]:
        """As added."""

class AbilityCheck(enum.Enum):
    """Whether an ability can be used, or why not."""

    OK = 0

    UNKNOWN = 1
    """There is no such ability in the data."""

    NOT_KNOWN = 2
    """The entity doesn't have it: Abilities.grant."""

    CASTING = 3
    """Something else, or the same."""

    COOLDOWN = 4
    """No charge left."""

    TAGS = 5
    """One that it needs isn't there, or one that blocks it is."""

    COST = 6
    """Not enough of an attribute."""

    NO_TARGET = 7
    """It has effects for a target, and there is none."""

class AbilityEventKind(enum.Enum):
    CAST_STARTED = 0
    """With a cast time."""

    USED = 1
    """Paid for, and its effects are on."""

    CAST_CANCELLED = 2
    """reason: OK = by AbilitySystem.cancel."""

    EFFECT_STARTED = 3
    """Also instant ones."""

    EFFECT_AGAIN = 4
    """It came again to somebody who had it."""

    EFFECT_ENDED = 5

class AbilityEvent:
    """See Application.on_ability_event."""

    @property
    def kind(self) -> AbilityEventKind: ...

    @property
    def entity(self) -> Entity:
        """Who uses the ability, or has the effect."""

    @property
    def other(self) -> Entity | None:
        """The target of the ability, or who caused the effect."""

    @property
    def name(self) -> str: ...

    @property
    def stacks(self) -> int:
        """Of the effect."""

    @property
    def reason(self) -> AbilityCheck:
        """Why the cast was cancelled."""

class AbilityStatus:
    """For the buttons of a HUD."""

    @property
    def check(self) -> AbilityCheck:
        """As if there was a target."""

    @property
    def charges(self) -> int: ...

    @property
    def max_charges(self) -> int: ...

    @property
    def recharge(self) -> float:
        """Seconds until the next charge is back, 0 if none is missing."""

    @property
    def cooldown(self) -> float:
        """How long that takes in all."""

class ActiveEffect:
    """See Abilities.effects."""

    @property
    def id(self) -> int: ...

    @property
    def effect(self) -> str: ...

    @property
    def source(self) -> Entity | None:
        """Who caused it."""

    @property
    def stacks(self) -> int: ...

    @property
    def duration(self) -> float:
        """Seconds. 0 = until it is removed."""

    @property
    def remaining(self) -> float: ...

class Abilities:
    """
    Component: what an entity can use, what it is casting, its tags and the effects that are on it. Application.abilities adds it to whatever gets an effect that lasts.
    """

    def __init__(self) -> None: ...

    def grant(self, ability: str) -> None: ...

    def revoke(self, ability: str) -> bool: ...

    @property
    def known(self) -> list[str]:
        """Names, as they were granted."""

    @property
    def casting(self) -> str | None:
        """The ability, or None."""

    @property
    def cast_time(self) -> float:
        """Seconds in all."""

    @property
    def cast_left(self) -> float: ...

    @property
    def effects(self) -> list[ActiveEffect]:
        """The oldest one first."""

    def add_tag(self, tag: str) -> None:
        """An own one, words with dots: "immune.fire"."""

    def remove_tag(self, tag: str) -> bool: ...

    def has_tag(self, tag: str) -> bool:
        """
        That one or a kind of it, its own or of an effect: "status" with "status.burning".
        """

class AbilitySystem:
    """
    See Application.abilities. What abilities and effects do is data: JSON with "format": "mge-abilities" (docs/schemas/abilities.schema.json, checked by `mge validate`). The application makes time go by for them in each fixed step, before on_fixed_update.
    """

    def load(self, path: str) -> None:
        """
        The file takes the place of the one before. Loading it again while the game runs changes the effects that are on, too.
        """

    def add(self, json: str) -> None:
        """
        The same from a string, on top of the file: abilities and effects of the same name replace those.
        """

    def cast(self, entity: Entity, ability: str, target: Entity | None = None) -> AbilityCheck:
        """Uses it, or starts casting it."""

    def can_cast(self, entity: Entity, ability: str, target: Entity | None = None) -> AbilityCheck: ...

    def cancel(self, entity: Entity) -> bool:
        """Stops what it is casting, which costs nothing then."""

    def status(self, entity: Entity, ability: str) -> AbilityStatus: ...

    def apply(self, target: Entity, effect: str, source: Entity | None = None) -> bool:
        """
        An effect without an ability: a trap, a projectile. False if a tag is missing or blocks it, or it is there and doesn't stack.
        """

    def remove(self, entity: Entity, effect: str) -> int:
        """Returns how many of that name ended."""

    def remove_tagged(self, entity: Entity, tag: str) -> int:
        """Those that give that tag or a kind of it."""

    def remove_id(self, entity: Entity, id: int) -> bool: ...

    def update(self, dt: float) -> None:
        """Time goes by, without a running application."""

class ItemEventKind(enum.Enum):
    ADDED = 0
    """Also from another inventory."""

    REMOVED = 1

    EQUIPPED = 2

    UNEQUIPPED = 3

    USED = 4

class ItemEvent:
    """See Application.on_item_event."""

    @property
    def kind(self) -> ItemEventKind: ...

    @property
    def entity(self) -> Entity: ...

    @property
    def item(self) -> str: ...

    @property
    def count(self) -> int: ...

    @property
    def slot(self) -> int:
        """Where it is, or was. The first one of several."""

    @property
    def instance(self) -> Entity | None: ...

class Item:
    """See ItemSystem.item."""

    @property
    def name(self) -> str: ...

    @property
    def title(self) -> str:
        """For the player."""

    @property
    def description(self) -> str: ...

    @property
    def tags(self) -> list[str]: ...

    @property
    def max_stack(self) -> int: ...

    @property
    def weight(self) -> float: ...

    @property
    def data(self) -> object:
        """
        What the game wrote in "data" in the file: icon, price… None if nothing.
        """

class InventorySlot:
    """See Inventory.slots. False if it's empty."""

    @property
    def item(self) -> str: ...

    @property
    def count(self) -> int: ...

    @property
    def instance(self) -> Entity | None:
        """Of one that isn't like the others: ItemSystem.give."""

    @property
    def name(self) -> str:
        """Of an equipment slot."""

    @property
    def accepts(self) -> str:
        """The tag that its item must have, "" = anything."""

    @property
    def equips(self) -> bool: ...

    def __bool__(self) -> bool: ...

class Inventory:
    """
    Component: slots with stacks of items, and equipment slots, whose items change the entity's Attributes. Application.items fills it.
    """

    def __init__(self, slots: int = 0) -> None: ...

    def add_slots(self, count: int, accepts: str = '') -> int:
        """
        accepts = a tag that the items must have. Returns the place of the first new one.
        """

    def add_equipment(self, name: str, accepts: str = '') -> int:
        """Returns its place."""

    def find(self, name: str) -> int | None:
        """The place of an equipment slot, or None."""

    def count(self, item: str) -> int:
        """Not those in equipment slots."""

    @property
    def slots(self) -> list[InventorySlot]:
        """As they are now: copies."""

    def __len__(self) -> int: ...

    def __getitem__(self, arg: int, /) -> InventorySlot: ...

class ItemSystem:
    """
    See Application.items. What items are is data: JSON with "format": "mge-items" (docs/schemas/items.schema.json, checked by `mge validate`). Slots are places in Inventory.slots; what isn't there is no error: nothing happens.
    """

    def load(self, path: str) -> None:
        """
        The file takes the place of the one before. Loading it again while the game runs changes the equipment that is on, too.
        """

    def add(self, json: str) -> None:
        """
        The same from a string, on top of the file: items of the same name replace those.
        """

    def item(self, name: str) -> Item | None:
        """What the data says about it, or None."""

    def give(self, entity: Entity, item: str, count: int = 1, instance: Entity | None = None) -> int:
        """
        Returns how many there was room for. instance = one that isn't like the others of its name, with an entity of the game's for its durability, its enchantments… It doesn't stack.
        """

    def room(self, entity: Entity, item: str) -> int:
        """As many as give could."""

    def take(self, entity: Entity, item: str, count: int = 1) -> int:
        """Not from equipment slots. Returns how many it had."""

    def discard(self, entity: Entity, slot: int, count: int | None = None) -> int:
        """None = all of them. Returns how many there were."""

    def move(self, source: Entity, source_slot: int, target: Entity, target_slot: int, count: int | None = None) -> int:
        """
        What a drag & drop does: into an empty slot, onto a stack of the same, or it changes places with something else. Returns how many moved.
        """

    def split(self, entity: Entity, slot: int, count: int) -> int | None:
        """Puts a part of a stack in an empty slot, and returns that, or None."""

    def equip(self, entity: Entity, slot: int) -> int | None:
        """Into the first equipment slot that accepts it: returns that, or None."""

    def unequip(self, entity: Entity, slot: int) -> int | None:
        """Returns where it went, or None."""

    def use(self, entity: Entity, slot: int, target: Entity | None = None) -> bool:
        """
        Puts the effects of the item on target (None = on whoever uses it). False, and it isn't used up, if none could be put.
        """

    def sort(self, entity: Entity) -> None:
        """Joins stacks and puts them in order."""

    def weight(self, entity: Entity) -> float:
        """Of everything, also what it wears."""

    def update(self) -> None:
        """New data, and inventories from a scene, without a running application."""

class QuestState(enum.Enum):
    INACTIVE = 0
    """Not started, or there is no such quest."""

    ACTIVE = 1

    DONE = 2

    FAILED = 3

    SKIPPED = 4
    """Objectives only: another way was taken, or the quest ended without it."""

class QuestEventKind(enum.Enum):
    STARTED = 0

    PROGRESS = 1
    """It counted. Objectives only."""

    DONE = 2

    FAILED = 3

    SKIPPED = 4
    """Objectives only."""

class QuestEvent:
    """See Application.on_quest_event."""

    @property
    def kind(self) -> QuestEventKind: ...

    @property
    def quest(self) -> str: ...

    @property
    def objective(self) -> str:
        """"" = the quest itself."""

    @property
    def count(self) -> int:
        """Of times, with a count."""

    @property
    def times(self) -> int: ...

class QuestObjective:
    """See Quest.objectives."""

    @property
    def name(self) -> str: ...

    @property
    def title(self) -> str:
        """For the player."""

    @property
    def description(self) -> str: ...

    @property
    def optional(self) -> bool: ...

    @property
    def data(self) -> object:
        """What the game wrote in "data" in the file. None if nothing."""

    @property
    def state(self) -> QuestState: ...

    @property
    def count(self) -> int:
        """Of times."""

    @property
    def times(self) -> int:
        """0 if it doesn't count."""

    @property
    def left(self) -> float | None:
        """Seconds until it fails, or None."""

class Quest:
    """See QuestLog.quest: how it is now."""

    @property
    def name(self) -> str: ...

    @property
    def title(self) -> str:
        """For the player."""

    @property
    def description(self) -> str: ...

    @property
    def data(self) -> object:
        """What the game wrote in "data" in the file: rewards… None if nothing."""

    @property
    def state(self) -> QuestState: ...

    @property
    def objectives(self) -> list[QuestObjective]:
        """As in the file."""

class QuestLog:
    """
    See Application.quests. What quests there are is data: JSON with "format": "mge-quests" (docs/schemas/quests.schema.json, checked by `mge validate`). The game says what happens (report), how things are (set), or that an objective is done (complete); the log finds out what that means and tells it in events.
    """

    def load(self, path: str) -> None:
        """
        The file takes the place of the one before. Quests that are active go on with the new data.
        """

    def add(self, json: str) -> None:
        """
        The same from a string, on top of the file: quests of the same name replace those.
        """

    def can_start(self, quest: str) -> bool:
        """Not started yet, and what it needs is there."""

    def start(self, quest: str) -> bool:
        """False if it can't."""

    def complete(self, quest: str, objective: str = '') -> bool:
        """
        An active one, or False. Without an objective: the whole quest, whatever is left of it.
        """

    def fail(self, quest: str, objective: str = '') -> bool:
        """The same."""

    def reset(self, quest: str) -> bool:
        """As if it had never started."""

    def report(self, event: str, subject: str = '', times: int = 1) -> int:
        """
        Something happened: ("killed", "wolf"). Returns how many objectives counted it.
        """

    def set(self, variable: str, value: bool | float | str) -> None:
        """What the "when" and "failWhen" of the data look at."""

    def get(self, variable: str) -> bool | float | str | None:
        """None if nobody has set it."""

    def state(self, quest: str, objective: str = '') -> QuestState: ...

    @property
    def started(self) -> list[str]:
        """The names of the quests that have started, in that order."""

    def quest(self, name: str) -> Quest | None:
        """What the data says about it and how far it is, or None."""

    def save(self) -> str:
        """How far the player is, and the variables, as JSON."""

    def restore(self, state: str) -> bool:
        """False, and nothing changes, if it isn't something that save returned."""

    def share_with_dialogue(self, dialogue: Dialogue) -> None:
        """
        Before a dialogue goes on: the quests get its variables, and it gets "active", "done"… in $quest_wolves and $quest_wolves_hunt, for its <<if>>s.
        """

    def run_command(self, dialogue: Dialogue) -> bool:
        """
        <<quest start wolves>>, <<quest complete wolves [reward]>>, <<quest fail wolves [hunt]>>, <<quest reset wolves>>, <<quest report talked shepherd [3]>>. Call it at DialogueStep.Command: False if it's another command. It shares before and after that.
        """

    def update(self, dt: float) -> None:
        """Time limits, without a running application."""

class ReplayMode(enum.Enum):
    OFF = 0

    RECORDING = 1

    PLAYING = 2

class Replay:
    """
    Application.replay: the input and the time of each frame in a file; played back, the game does the same again. Without code: MGE_RECORD=<file> and MGE_REPLAY=<file>.
    """

    def record(self, path: str) -> None:
        """In on_init. The file has what was recorded up to a crash."""

    def play(self, path: str, real_time: bool = False) -> None:
        """
        In on_init. The application stops at its end. real_time: as fast as it was, to watch it; if not, as fast as it can.
        """

    @property
    def mode(self) -> ReplayMode: ...

    def value(self, name: str, now: int) -> int:
        """
        Something that is different each time: a seed, the date. Recording or without a replay this is now; playing, what it was then. Ask in the same order for the same name.
        """

    def add_state(self, *values) -> None:
        """
        In on_update: this is part of the state that is compared after each frame, for a game that keeps it outside of entities. Numbers, strings, lists... whatever has the same repr() when it is the same. Without any call, what is compared is the Transform of every entity.
        """

    @property
    def frame(self) -> int:
        """Recorded or played so far."""

    @property
    def frame_count(self) -> int:
        """Of the file that is played."""

    @property
    def diverged_at(self) -> int:
        """The first frame that had another state (from 1), or 0."""

class Touch:
    """A finger on the screen, in pixels of the window like the mouse."""

    @property
    def id(self) -> int:
        """The same until it is lifted."""

    @property
    def position(self) -> tuple[float, float]: ...

    @property
    def start(self) -> tuple[float, float]: ...

    @property
    def delta(self) -> tuple[float, float]:
        """Movement this frame."""

    @property
    def pressure(self) -> float: ...

    @property
    def began(self) -> bool:
        """This frame. A quick tap begins and ends in the same one."""

    @property
    def ended(self) -> bool:
        """This frame; it isn't there in the next one."""

    @property
    def cancelled(self) -> bool:
        """Ended because the system took it: not a tap."""

class GestureType(enum.Enum):
    TAP = 0

    LONG_PRESS = 1

    SWIPE = 2

class Gesture:
    @property
    def type(self) -> GestureType: ...

    @property
    def touch(self) -> int:
        """The id of the finger."""

    @property
    def position(self) -> tuple[float, float]:
        """Where it ended."""

    @property
    def start(self) -> tuple[float, float]: ...

    @property
    def seconds(self) -> float:
        """How long it was down."""

    @property
    def taps(self) -> int:
        """1, 2 for a double tap... The first one was told as a tap, too."""

    @property
    def direction(self) -> tuple[float, float]:
        """Of a swipe: (1, 0) right, (-1, 0) left, (0, 1) down, (0, -1) up."""

    @property
    def velocity(self) -> tuple[float, float]:
        """Pixels per second."""

class TouchTransform:
    @property
    def fingers(self) -> int: ...

    @property
    def center(self) -> tuple[float, float]:
        """Between them."""

    @property
    def pan(self) -> tuple[float, float]: ...

    @property
    def scale(self) -> float:
        """Pinch: multiply the zoom by it."""

    @property
    def rotation(self) -> float:
        """Radians, clockwise."""

class GestureSettings:
    """
    Input.gesture_settings, in pixels: on a phone, a finger covers about 40.
    """

    @property
    def slop(self) -> float:
        """A finger that moved less than this is still."""

    @slop.setter
    def slop(self, arg: float, /) -> None: ...

    @property
    def rotation_slop(self) -> float:
        """Radians, before two fingers turn."""

    @rotation_slop.setter
    def rotation_slop(self, arg: float, /) -> None: ...

    @property
    def tap_seconds(self) -> float: ...

    @tap_seconds.setter
    def tap_seconds(self, arg: float, /) -> None: ...

    @property
    def double_tap_seconds(self) -> float: ...

    @double_tap_seconds.setter
    def double_tap_seconds(self, arg: float, /) -> None: ...

    @property
    def double_tap_distance(self) -> float: ...

    @double_tap_distance.setter
    def double_tap_distance(self, arg: float, /) -> None: ...

    @property
    def long_press_seconds(self) -> float: ...

    @long_press_seconds.setter
    def long_press_seconds(self, arg: float, /) -> None: ...

    @property
    def swipe_distance(self) -> float: ...

    @swipe_distance.setter
    def swipe_distance(self, arg: float, /) -> None: ...

    @property
    def swipe_seconds(self) -> float: ...

    @swipe_seconds.setter
    def swipe_seconds(self, arg: float, /) -> None: ...

class TouchButton:
    """What ui.touch_button returns. As a bool: pressed."""

    @property
    def down(self) -> bool: ...

    @property
    def pressed(self) -> bool:
        """This frame."""

    @property
    def released(self) -> bool: ...

    def __bool__(self) -> bool: ...

class ColorDeficiency(enum.Enum):
    """Which cones are missing or weak."""

    NONE = 0

    PROTAN = 1

    DEUTAN = 2

    TRITAN = 3

    ACHROMAT = 4

class ColorVision:
    """
    simulate=True: the game as somebody with it sees it, to check it. False: what they can't tell apart is moved to colours that they can, as an option for the player.
    """

    def __init__(self, deficiency: ColorDeficiency, simulate: bool = False, strength: float = 1.0) -> None: ...

    @property
    def deficiency(self) -> ColorDeficiency: ...

    @deficiency.setter
    def deficiency(self, arg: ColorDeficiency, /) -> None: ...

    @property
    def simulate(self) -> bool: ...

    @simulate.setter
    def simulate(self, arg: bool, /) -> None: ...

    @property
    def strength(self) -> float:
        """0-1: most people have a part of it."""

    @strength.setter
    def strength(self, arg: float, /) -> None: ...

def apply_color_vision(vision: ColorVision, color: _Sequence[float]) -> list[float]:
    """
    What Application.set_color_vision does, for one colour: to choose or test a palette.
    """

def contrast_ratio(a: _Sequence[float], b: _Sequence[float]) -> float:
    """
    Of two colours, 1 to 21 (WCAG 2): text needs 4.5, or 3 if it is large, and 7 with high contrast.
    """

class SubtitleSettings:
    """Subtitles.settings: options for the player."""

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def captions(self) -> bool:
        """Also sounds, [Door creaks]."""

    @captions.setter
    def captions(self, arg: bool, /) -> None: ...

    @property
    def speaker_names(self) -> bool: ...

    @speaker_names.setter
    def speaker_names(self, arg: bool, /) -> None: ...

    @property
    def speaker_colors(self) -> bool: ...

    @speaker_colors.setter
    def speaker_colors(self, arg: bool, /) -> None: ...

    @property
    def text_scale(self) -> float:
        """On top of the scales of the UI."""

    @text_scale.setter
    def text_scale(self, arg: float, /) -> None: ...

    @property
    def background(self) -> float:
        """0-1: the box behind the text."""

    @background.setter
    def background(self, arg: float, /) -> None: ...

    @property
    def characters_per_second(self) -> float:
        """To read; only for lines without a length."""

    @characters_per_second.setter
    def characters_per_second(self, arg: float, /) -> None: ...

    @property
    def min_seconds(self) -> float: ...

    @min_seconds.setter
    def min_seconds(self, arg: float, /) -> None: ...

    @property
    def max_seconds(self) -> float: ...

    @max_seconds.setter
    def max_seconds(self, arg: float, /) -> None: ...

    @property
    def characters_per_line(self) -> int: ...

    @characters_per_line.setter
    def characters_per_line(self, arg: int, /) -> None: ...

    @property
    def lines(self) -> int:
        """Longer texts are shown in parts."""

    @lines.setter
    def lines(self, arg: int, /) -> None: ...

class SubtitleCue:
    """One that is shown."""

    @property
    def speaker(self) -> str: ...

    @property
    def text(self) -> str: ...

    @property
    def caption(self) -> bool:
        """A sound, not a voice."""

    @property
    def start(self) -> float: ...

    @property
    def end(self) -> float: ...

class SubtitleTrack:
    """An .srt or .vtt file, for a video or a cutscene."""

    @staticmethod
    def load(path: str) -> SubtitleTrack:
        """Relative to the asset root, also in packs."""

    @staticmethod
    def parse(text: str) -> SubtitleTrack: ...

    @property
    def cues(self) -> list[SubtitleCue]: ...

class Subtitles:
    """
    Application.subtitles: who says what, for as long as it takes to say or to read. They move on with the time of the game. Texts may have {#ffcc00}colour{/} and {b}bold{/b}.
    """

    @property
    def settings(self) -> SubtitleSettings: ...

    def say(self, speaker: str, text: str, seconds: float = 0.0, delay: float = 0.0) -> None:
        """
        seconds: how long the voice speaks, 0 = as long as it takes to read. Another line of the same speaker ends the one before; those of others are shown together.
        """

    def caption(self, sound: str, seconds: float = 0.0, delay: float = 0.0) -> None:
        """A sound that matters."""

    def follow(self, track: SubtitleTrack | None, seconds: float = 0.0) -> None:
        """
        What the track has at this second, instead of the last call: each frame, with the time of the video or cutscene. None takes it away.
        """

    def clear(self) -> None:
        """Skipped: also what is still to come."""

    @property
    def visible(self) -> list[SubtitleCue]:
        """Oldest first."""

    def set_speaker_color(self, speaker: str, color: _Sequence[float]) -> None:
        """
        Without one of their own, speakers get one of a few that differ also for the colour-blind.
        """

    def draw(self, bottom: float = 40.0) -> None:
        """
        Between ui.begin and ui.end. bottom: left free below, x the scale of the UI.
        """

class FogState(enum.Enum):
    HIDDEN = 0

    EXPLORED = 1
    """Seen before, not now."""

    VISIBLE = 2

class FogViewer:
    """Component: an entity (with a Transform) that sees the cells around it."""

    def __init__(self, radius: float = 8.0, team: int = 0, eye_height: float = 0.0) -> None: ...

    @property
    def radius(self) -> float:
        """In cells."""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def team(self) -> int:
        """0 to 7."""

    @property
    def eye_height(self) -> float:
        """
        Sees over what is up to this much higher than its ground. math.inf: over everything.
        """

    @eye_height.setter
    def eye_height(self, arg: float, /) -> None: ...

class FogOfWar:
    """
    What each team sees of a grid of cells (x, y), and what it has seen. Cell (x, y) covers origin + [x, x + 1) by [y, y + 1), times cell_size, of the ground plane.
    """

    def __init__(self, width: int, height: int) -> None:
        """All hidden and flat."""

    @property
    def size(self) -> tuple[int, int]: ...

    def set_height(self, cell: tuple[int, int], height: float) -> None:
        """
        A cell that is higher than a viewer's eyes can be seen, but not what is behind it. math.inf: nobody sees over it.
        """

    def share_sight(self, team: int, for_team: int, on: bool = True) -> None:
        """
        What `team` sees also counts for `for_team`, but not the other way round.
        """

    def state(self, cell: tuple[int, int], team: int = 0) -> FogState: ...

    def visible(self, cell: tuple[int, int], team: int = 0) -> bool: ...

    def look(self, viewer: int, cell: tuple[int, int], how: FogViewer) -> None:
        """
        A viewer of the game's own, by a number that it chooses. Call it again whenever it moves.
        """

    def forget(self, viewer: int) -> None: ...

    def update(self, world: World, origin: tuple[float, float] = (0.0, 0.0), cell_size: float = 1.0) -> None:
        """In on_fixed_update: looks where all the FogViewers are now."""

    def explore(self, cell: tuple[int, int], team: int = 0) -> None:
        """As if it had been seen."""

    def explore_all(self, team: int = 0) -> None: ...

    @property
    def revision(self) -> int:
        """Changes with what is visible or explored."""

    def save(self) -> str:
        """What was explored, as JSON."""

    def load(self, saved: str) -> bool:
        """False, and nothing changes, if it isn't that, or of another size."""

class FogPicture:
    """
    A team's fog as a picture to draw over the map: black, with an alpha that fades.
    """

    def __init__(self) -> None: ...

    @property
    def hidden(self) -> float:
        """Alpha of what is hidden."""

    @hidden.setter
    def hidden(self, arg: float, /) -> None: ...

    @property
    def explored(self) -> float:
        """Alpha of what is explored. What is visible has 0."""

    @explored.setter
    def explored(self, arg: float, /) -> None: ...

    @property
    def fade_seconds(self) -> float:
        """From hidden to visible."""

    @fade_seconds.setter
    def fade_seconds(self, arg: float, /) -> None: ...

    def update(self, fog: FogOfWar, team: int, dt: float) -> bool:
        """True if a pixel changed."""

    @property
    def pixels(self) -> bytes:
        """width * height RGBA pixels, first the row y = 0."""

class Selectable:
    """Component: what the player can choose."""

    def __init__(self, radius: float = 0.5, team: int = 0, kind: int = 0, priority: int = 0) -> None: ...

    @property
    def radius(self) -> float:
        """Around the Transform's position."""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def team(self) -> int: ...

    @team.setter
    def team(self, arg: int, /) -> None: ...

    @property
    def kind(self) -> int:
        """Those that Selection.kind_at takes together."""

    @kind.setter
    def kind(self, arg: int, /) -> None: ...

    @property
    def priority(self) -> int:
        """A box takes only the ones with the highest: units before buildings."""

    @priority.setter
    def priority(self, arg: int, /) -> None: ...

    @property
    def selected(self) -> bool:
        """Written by the Selection."""

class ScreenView:
    """
    A camera and the size of what it is drawn to: see Application.screen_view. Points are pixels, origin top left, y down.
    """

    def __init__(self, view_projection: Mat4, width: float, height: float) -> None: ...

    def project(self, position: Vec3, radius: float = 0.0) -> tuple[Vec2, float] | None:
        """
        Where a sphere is on the screen (point, radius), or None behind the camera.
        """

    def ground(self, point: Vec2, y: float = 0.0) -> Vec3 | None:
        """Where the line of sight through a point meets the height y, or None."""

    def entity_at(self, world: World, point: Vec2, slop: float = 4.0) -> Entity | None:
        """
        The Selectable under a point, of any team, or at most `slop` pixels from it. None if none is.
        """

class SelectMode(enum.Enum):
    REPLACE = 0

    ADD = 1

    TOGGLE = 2
    """Those that are in it leave."""

class Selection:
    """
    What one player has chosen, of one team (-1 = any). Entities that are gone leave by themselves.
    """

    def __init__(self, team: int = 0) -> None: ...

    @property
    def team(self) -> int: ...

    @team.setter
    def team(self, arg: int, /) -> None: ...

    def entities(self, world: World) -> list[Entity]: ...

    def click(self, world: World, view: ScreenView, point: Vec2, mode: SelectMode = SelectMode.REPLACE) -> list[Entity]: ...

    def box(self, world: World, view: ScreenView, a: Vec2, b: Vec2, mode: SelectMode = SelectMode.REPLACE) -> list[Entity]:
        """All that the box between two opposite corners touches."""

    def kind_at(self, world: World, view: ScreenView, point: Vec2, mode: SelectMode = SelectMode.REPLACE) -> list[Entity]:
        """All on the screen of the same kind as the one there (a double click)."""

    def select(self, world: World, entities: _Sequence[Entity], mode: SelectMode = SelectMode.REPLACE) -> list[Entity]:
        """[] clears it."""

    def store(self, world: World, group: int) -> None:
        """Keeps what is chosen as a group, 0 to 9."""

    def recall(self, world: World, group: int, mode: SelectMode = SelectMode.REPLACE) -> bool:
        """Chooses it again. False, and nothing changes, if nobody is left."""

class NavAgent:
    """Component: how a unit moves."""

    def __init__(self, max_speed: float = 3.0, max_accel: float = 20.0, radius: float = 0.30000001192092896, separation: float = 4.0) -> None: ...

    @property
    def max_speed(self) -> float: ...

    @max_speed.setter
    def max_speed(self, arg: float, /) -> None: ...

    @property
    def max_accel(self) -> float: ...

    @max_accel.setter
    def max_accel(self, arg: float, /) -> None: ...

    @property
    def radius(self) -> float:
        """They keep twice this between them."""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def separation(self) -> float:
        """How hard they push each other away."""

    @separation.setter
    def separation(self, arg: float, /) -> None: ...

    @property
    def velocity(self) -> Vec2:
        """x and z."""

class Formation(enum.Enum):
    BOX = 0

    LINE = 1
    """About four times as wide as deep."""

    COLUMN = 2
    """About four times as deep as wide."""

    WEDGE = 3

    CIRCLE = 4

def formation_offsets(formation: Formation, count: int, spacing: float) -> list[Vec2]:
    """
    The places around (0, 0), the front ones first: x (right), y (forward).
    """

class UnitOrders:
    """Component that GroupOrders adds to the units that it gives an order."""

    @property
    def moving(self) -> bool: ...

    @property
    def hold(self) -> bool:
        """Stands still for now, because it shoots or so, and goes on later."""

    @hold.setter
    def hold(self, arg: bool, /) -> None: ...

    @property
    def places(self) -> list[Vec2]:
        """Where it still has to go: x and z."""

class GroupOrders:
    """
    Walks groups of units (entities with a Transform and a NavAgent) around the obstacles of a grid, each one to its own place in a formation.
    """

    def __init__(self, width: int, height: int, costs: _Sequence[float], origin: tuple[float, float] = (0.0, 0.0), cell_size: float = 1.0) -> None:
        """costs: as for find_grid_path."""

    def set_cost(self, cell: tuple[int, int], cost: float) -> None:
        """Something was built or torn down: units on their way go around it."""

    def move(self, world: World, units: _Sequence[Entity], target: Vec3, formation: Formation = Formation.BOX, spacing: float = 0.0, facing: Vec2 | None = None, queue: bool = False, keep_together: bool = True) -> int:
        """
        spacing 0: 2.5 times the largest radius. facing: x and z; None = the way they are going. queue: after what they are doing. keep_together: all as fast as the slowest one. Those that can't get there go as close as they can. Returns how many obey.
        """

    def stop(self, world: World, units: _Sequence[Entity]) -> None:
        """They stay where they are. Also for units that the game puts elsewhere."""

    def step(self, world: World, dt: float) -> None:
        """Moves all the units. In on_fixed_update."""

class TerrainMove:
    """What Terrain.move_capsule returns."""

    @property
    def feet(self) -> Vec3: ...

    @property
    def ground_normal(self) -> Vec3: ...

    @property
    def grounded(self) -> bool: ...

    @property
    def on_steep_slope(self) -> bool:
        """Steeper than it can climb."""

    @property
    def hit_wall(self) -> bool: ...

class TerrainRule:
    """
    Where a layer grows by itself, for Terrain.apply_rules. Heights in the world, slopes in degrees (0 is flat); noise (0 to 1) leaves patches without it.
    """

    def __init__(self, layer: int, min_height: float = float('-inf'), max_height: float = float('inf'), height_blend: float = 4.0, min_slope: float = 0.0, max_slope: float = 90.0, slope_blend: float = 6.0, strength: float = 1.0, noise: float = 0.0, noise_size: float = 24.0, seed: int = 0) -> None: ...

    @property
    def layer(self) -> int: ...

class Terrain:
    """
    Ground as a grid of heights (#525), x to the right and z towards the camera, drawn with less detail in the distance: Renderer.draw_terrain in on_render. Rigid bodies (rigid_body) and capsules (move_capsule) stand on it, and all of them follow the edits. Everything but the drawing works in headless apps too.
    """

    def __init__(self, samples_x: int, samples_z: int, spacing: float = 1.0, origin: Vec3 = ..., app: Application | None = None) -> None:
        """
        Flat. 2049 x 2049 samples with a spacing of 1 are 4 square kilometres; origin is where the first one is.
        """

    @staticmethod
    def from_png(path: str, min_height: float, max_height: float, spacing: float = 1.0, origin: Vec3 = ..., app: Application | None = None) -> Terrain:
        """
        From the brightness of a PNG, its top row at the lowest z: black is min_height, white max_height.
        """

    @property
    def size(self) -> tuple[int, int]:
        """Samples along x and z."""

    @property
    def spacing(self) -> float: ...

    @property
    def origin(self) -> Vec3:
        """
        Where the first sample is. Moves everything on it but the bodies made of it: move their Transform.
        """

    @origin.setter
    def origin(self, arg: Vec3, /) -> None: ...

    def heights(self) -> bytes:
        """
        Over the origin, row after row, as 32-bit floats: numpy.frombuffer(t.heights(), 'f4').
        """

    def set_heights(self, heights: object) -> None:
        """A NumPy array of floats, or any sequence of numbers."""

    def add_noise(self, seed: int = 0, height: float = 20.0, size: float = 200.0, octaves: int = 5, bend: float = 0.0, ridged: bool = False, sharpness: float = 2.0) -> None:
        """
        Adds hills to the heights that there are: from -height to height, or ranges of mountains from 0 to height with ridged. size: of the largest; bend: how far, in metres, everything is pushed around, for less regular shapes.
        """

    def raise_ground(self, x: float, z: float, radius: float, amount: float) -> None:
        """
        A round brush, strongest in the middle; a negative amount digs. After an edit, wake the bodies that lie there.
        """

    def flatten(self, x: float, z: float, radius: float, height: float, strength: float = 1.0) -> None:
        """Towards a height in the world."""

    def smooth(self, x: float, z: float, radius: float, strength: float = 0.5) -> None: ...

    def smooth_all(self, times: int = 1) -> None: ...

    def height_at(self, x: float, z: float) -> float:
        """In the world; beyond the border as at the border."""

    def normal_at(self, x: float, z: float) -> Vec3: ...

    def raycast(self, origin: Vec3, direction: Vec3, max_distance: float) -> tuple[Vec3, Vec3] | None:
        """(point, normal) of the ground that a ray meets, or None."""

    def paint(self, x: float, z: float, radius: float, layer: int, strength: float = 1.0) -> None:
        """One of the 8 layers takes the place of the others, most in the middle."""

    def apply_rules(self, rules: _Sequence[TerrainRule]) -> None:
        """Each rule covers what is there with its layer, one after the other."""

    def layer_at(self, x: float, z: float) -> int:
        """The layer with the most weight, e.g. for the sound of steps."""

    def set_layer(self, index: int, albedo: Texture2D | None = None, normal: Texture2D | None = None, metallic_roughness: Texture2D | None = None, color: Vec3 = ..., tile_size: float = 4.0, roughness: float = 1.0, metallic: float = 0.0, normal_scale: float = 1.0, triplanar: bool = False) -> None:
        """
        What a layer looks like: the textures are copied. tile_size: in the world, for one copy of the picture; triplanar: also seen from the sides, for cliffs.
        """

    def set_look(self, detail: float = 128.0, texture_size: int = 512, pbr: bool = False, receives_decals: bool = True, variation: float = 0.0, variation_size: float = 40.0) -> None:
        """
        detail: up to how many samples from the camera all are drawn (96 or more). texture_size: of a layer, only before the first set_layer. variation (0 to 1): brighter and darker patches, so that one doesn't see the pictures repeat.
        """

    def move_capsule(self, feet: Vec3, radius: float, height: float, delta: Vec3, max_slope: float = 45.0, was_grounded: bool = False) -> TerrainMove:
        """
        Moves an upright capsule, such as a character, along the ground. was_grounded: after the last step, so that it stays on the ground downhill. Gravity is part of delta.
        """

    def rigid_body(self) -> RigidBody:
        """A RigidBody of the ground, for an entity with a Transform at 0, 0, 0."""

class SystemPhase(enum.Enum):
    FIXED = 0

    UPDATE = 1

    RENDER = 2

FIXED: SystemPhase = SystemPhase.FIXED

UPDATE: SystemPhase = SystemPhase.UPDATE

RENDER: SystemPhase = SystemPhase.RENDER

class Entity:
    def __init__(self) -> None: ...

    @property
    def id(self) -> int: ...

    @property
    def index(self) -> int: ...

    @property
    def generation(self) -> int: ...

    @property
    def is_null(self) -> bool: ...

    def __eq__(self, arg: Entity, /) -> bool: ...

    def __ne__(self, arg: Entity, /) -> bool: ...

    def __hash__(self) -> int: ...

    def __repr__(self) -> str: ...

class Transform:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, position: Vec3 = ..., rotation: Quat = ..., scale: Vec3 = ...) -> None: ...

    @property
    def position(self) -> Vec3: ...

    @position.setter
    def position(self, arg: Vec3, /) -> None: ...

    @property
    def rotation(self) -> Quat: ...

    @rotation.setter
    def rotation(self, arg: Quat, /) -> None: ...

    @property
    def scale(self) -> Vec3: ...

    @scale.setter
    def scale(self, arg: Vec3, /) -> None: ...

    def forward(self) -> Vec3: ...

    def right(self) -> Vec3: ...

    def up(self) -> Vec3: ...

    def matrix(self) -> Mat4: ...

    def __repr__(self) -> str: ...

class Camera:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, fov_y: float = 1.0471975803375244, near_plane: float = 0.10000000149011612, far_plane: float = 1000.0, is_orthographic: bool = False, ortho_size: float = 10.0) -> None: ...

    @property
    def fov_y(self) -> float: ...

    @fov_y.setter
    def fov_y(self, arg: float, /) -> None: ...

    @property
    def fov(self) -> float: ...

    @fov.setter
    def fov(self, arg: float, /) -> None: ...

    @property
    def near_plane(self) -> float: ...

    @near_plane.setter
    def near_plane(self, arg: float, /) -> None: ...

    @property
    def far_plane(self) -> float: ...

    @far_plane.setter
    def far_plane(self, arg: float, /) -> None: ...

    @property
    def is_orthographic(self) -> bool: ...

    @is_orthographic.setter
    def is_orthographic(self, arg: bool, /) -> None: ...

    @property
    def ortho_size(self) -> float: ...

    @ortho_size.setter
    def ortho_size(self, arg: float, /) -> None: ...

    def __repr__(self) -> str: ...

class CharacterController:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, mode: int = 0, speed: float = 5.0, jump_speed: float = 8.0, gravity: float = 20.0, is_grounded: bool = False) -> None: ...

    @property
    def mode(self) -> int: ...

    @mode.setter
    def mode(self, arg: int, /) -> None: ...

    @property
    def speed(self) -> float: ...

    @speed.setter
    def speed(self, arg: float, /) -> None: ...

    @property
    def jump_speed(self) -> float: ...

    @jump_speed.setter
    def jump_speed(self, arg: float, /) -> None: ...

    @property
    def gravity(self) -> float: ...

    @gravity.setter
    def gravity(self, arg: float, /) -> None: ...

    @property
    def is_grounded(self) -> bool: ...

    @is_grounded.setter
    def is_grounded(self, arg: bool, /) -> None: ...

    def __repr__(self) -> str: ...

class World:
    def __init__(self) -> None: ...

    def register_component(self, cls: object, name: object | None = None, factory: object | None = None) -> None:
        """
        Makes a Python component class part of scenes and streamed cells, under `name` (default: the class name). factory() builds a default instance (default: the class itself); its public attributes are the saved fields and their values give the types.
        """

    def save_scene(self, path: object) -> None:
        """
        Saves every entity with registered components as mge-scene JSON (atomic replace).
        """

    def load_scene(self, path: object) -> list[Entity]:
        """
        Adds a scene file's entities to the world and returns them, in file order.
        """

    def scene_to_json(self) -> str:
        """The scene as text (what save_scene writes)."""

    def scene_from_json(self, text: str) -> list[Entity]:
        """Adds the entities of a scene given as text and returns them."""

    def create(self) -> Entity: ...

    def destroy(self, entity: Entity) -> None: ...

    def is_alive(self, entity: Entity) -> bool: ...

    def add(self, entity: Entity, component: object) -> None: ...

    def has(self, entity: Entity, component_type: object) -> bool: ...

    def get(self, entity: Entity, component_type: object) -> object: ...

    def remove(self, entity: Entity, component_type: object) -> None: ...

    def each(self, *args) -> object: ...

    def add_system(self, phase: object, name: str, fn: object) -> None: ...

    def clear(self) -> None: ...

class AssetState(enum.Enum):
    LOADING = 0

    READY = 1

    FAILED = 2

class Tonemap(enum.Enum):
    NONE = 0

    ACES = 1

    AGX = 2

class Antialiasing(enum.Enum):
    NONE = 0

    FXAA = 1

    SMAA = 2

    TAA = 3
    """
    Averages the last frames: also quiets what flickers. FXAA with several window views.
    """

class AssetProgress:
    @property
    def requested(self) -> int: ...

    @property
    def completed(self) -> int:
        """Finished, ready or failed."""

    @property
    def failed(self) -> int: ...

    @property
    def fraction(self) -> float:
        """completed / requested (1 when nothing was)."""

def mount_asset_pack(path: str) -> None:
    """
    Mounts a pack written by `mge pack`: every loader reads it first, with the same relative paths.
    """

def unmount_asset_packs() -> None: ...

def asset_exists(path: str) -> bool:
    """In a mounted pack or under the asset root."""

class PointLight:
    def __init__(self, color: Vec3 = ..., intensity: float = 1.0, range: float = 6.0, enabled: bool = True, cast_shadow: bool = False) -> None:
        """Component: a light at its entity's Transform that fades to 0 at range."""

    @property
    def color(self) -> Vec3: ...

    @color.setter
    def color(self, arg: Vec3, /) -> None: ...

    @property
    def intensity(self) -> float: ...

    @intensity.setter
    def intensity(self, arg: float, /) -> None: ...

    @property
    def range(self) -> float: ...

    @range.setter
    def range(self, arg: float, /) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def cast_shadow(self) -> bool: ...

    @cast_shadow.setter
    def cast_shadow(self, arg: bool, /) -> None: ...

class SpotLight:
    def __init__(self, color: Vec3 = ..., intensity: float = 2.0, range: float = 12.0, inner_angle: float = 20.0, outer_angle: float = 30.0, enabled: bool = True, cast_shadow: bool = False) -> None:
        """
        Component: a cone along its entity's -Z; angles in degrees from the axis.
        """

    @property
    def color(self) -> Vec3: ...

    @color.setter
    def color(self, arg: Vec3, /) -> None: ...

    @property
    def intensity(self) -> float: ...

    @intensity.setter
    def intensity(self, arg: float, /) -> None: ...

    @property
    def range(self) -> float: ...

    @range.setter
    def range(self, arg: float, /) -> None: ...

    @property
    def inner_angle(self) -> float: ...

    @inner_angle.setter
    def inner_angle(self, arg: float, /) -> None: ...

    @property
    def outer_angle(self) -> float: ...

    @outer_angle.setter
    def outer_angle(self, arg: float, /) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def cast_shadow(self) -> bool: ...

    @cast_shadow.setter
    def cast_shadow(self, arg: bool, /) -> None: ...

class DecalMaterial:
    def __init__(self, albedo: Texture2D | None = None, normal: Texture2D | None = None, metallic_roughness: Texture2D | None = None, roughness: float = 1.0, metallic: float = 0.0, normal_scale: float = 1.0, albedo_strength: float = 1.0, emissive: float = 0.0) -> None:
        """
        What a Decal looks like, for Renderer.set_decal_material, which copies the textures. The alpha of albedo says where there is something; albedo_strength 0 changes only the normal and the roughness; emissive: how much of the colour shines by itself.
        """

class Decal:
    def __init__(self, material: str = '', size: Vec3 = ..., color: Vec4 = ..., max_angle: float = 80.0, order: int = 0, lifetime: float = 0.0, fade: float = 1.0, enabled: bool = True) -> None:
        """
        Component: a picture projected onto the surfaces in a box around its entity's Transform, looking along its +Z. The order of those that overlap: `order`, then the newer on top.
        """

    @property
    def material(self) -> str: ...

    @material.setter
    def material(self, arg: str, /) -> None: ...

    @property
    def size(self) -> Vec3:
        """Width, height, and depth of what it covers."""

    @size.setter
    def size(self, arg: Vec3, /) -> None: ...

    @property
    def color(self) -> Vec4:
        """Times that of the material; alpha is the opacity."""

    @color.setter
    def color(self, arg: Vec4, /) -> None: ...

    @property
    def max_angle(self) -> float:
        """
        Surfaces turned away by more degrees than this don't get it. 180: all do.
        """

    @max_angle.setter
    def max_angle(self, arg: float, /) -> None: ...

    @property
    def order(self) -> int: ...

    @order.setter
    def order(self, arg: int, /) -> None: ...

    @property
    def lifetime(self) -> float:
        """Seconds until the entity is destroyed; 0 = never."""

    @lifetime.setter
    def lifetime(self, arg: float, /) -> None: ...

    @property
    def fade(self) -> float:
        """Of the lifetime, how many seconds it takes to disappear."""

    @fade.setter
    def fade(self, arg: float, /) -> None: ...

    @property
    def age(self) -> float:
        """Grows by itself in an app."""

    @age.setter
    def age(self, arg: float, /) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

def decal_transform(point: Vec3, normal: Vec3, angle: float = 0.0) -> Transform:
    """
    The Transform of a Decal on a surface, such as where a ray hit: upright on a wall, and turned counter-clockwise by angle degrees.
    """

class ShadowSettings:
    def __init__(self, enabled: bool = True, resolution: int = 2048, cascade_count: int = 3, max_distance: float = 60.0, depth_bias: float = 0.0007999999797903001, normal_offset: float = 1.5, local_lights: int = 4) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def resolution(self) -> int:
        """Per cascade."""

    @resolution.setter
    def resolution(self, arg: int, /) -> None: ...

    @property
    def cascade_count(self) -> int:
        """1 to 4."""

    @cascade_count.setter
    def cascade_count(self, arg: int, /) -> None: ...

    @property
    def max_distance(self) -> float:
        """Shadows fade out at this view distance."""

    @max_distance.setter
    def max_distance(self, arg: float, /) -> None: ...

    @property
    def depth_bias(self) -> float: ...

    @depth_bias.setter
    def depth_bias(self, arg: float, /) -> None: ...

    @property
    def normal_offset(self) -> float:
        """In shadow texels."""

    @normal_offset.setter
    def normal_offset(self, arg: float, /) -> None: ...

    @property
    def local_lights(self) -> int:
        """How many point/spot lights with cast_shadow get a shadow."""

    @local_lights.setter
    def local_lights(self, arg: int, /) -> None: ...

class PostSettings:
    def __init__(self, bloom: bool = False, bloom_threshold: float = 0.800000011920929, bloom_intensity: float = 0.6000000238418579, tonemap: Tonemap = Tonemap.NONE, exposure: float = 1.0, antialiasing: Antialiasing = Antialiasing.NONE, vignette: float = 0.0, saturation: float = 1.0, contrast: float = 1.0, render_scale: float = 1.0, motion_blur: float = 0.0) -> None:
        """Every effect off by default."""

    @staticmethod
    def modern() -> PostSettings:
        """SSAO, bloom, ACES, FXAA, a slight grade and a soft vignette."""

    @staticmethod
    def ps1() -> PostSettings:
        """Low resolution and 15-bit colour with dithering."""

    @property
    def bloom(self) -> bool: ...

    @bloom.setter
    def bloom(self, arg: bool, /) -> None: ...

    @property
    def bloom_threshold(self) -> float:
        """Brightness where bloom starts."""

    @bloom_threshold.setter
    def bloom_threshold(self, arg: float, /) -> None: ...

    @property
    def bloom_intensity(self) -> float: ...

    @bloom_intensity.setter
    def bloom_intensity(self, arg: float, /) -> None: ...

    @property
    def tonemap(self) -> Tonemap: ...

    @tonemap.setter
    def tonemap(self, arg: Tonemap, /) -> None: ...

    @property
    def exposure(self) -> float: ...

    @exposure.setter
    def exposure(self, arg: float, /) -> None: ...

    @property
    def antialiasing(self) -> Antialiasing: ...

    @antialiasing.setter
    def antialiasing(self, arg: Antialiasing, /) -> None: ...

    @property
    def vignette(self) -> float:
        """0 = off, 1 = black corners."""

    @vignette.setter
    def vignette(self, arg: float, /) -> None: ...

    @property
    def saturation(self) -> float:
        """1 = unchanged."""

    @saturation.setter
    def saturation(self, arg: float, /) -> None: ...

    @property
    def contrast(self) -> float:
        """1 = unchanged."""

    @contrast.setter
    def contrast(self, arg: float, /) -> None: ...

    @property
    def render_scale(self) -> float:
        """Below 1 renders smaller and upscales (pixelated)."""

    @render_scale.setter
    def render_scale(self, arg: float, /) -> None: ...

    @property
    def motion_blur(self) -> float:
        """0 = off, 0.5 = the shutter is open half of the frame, as in films."""

    @motion_blur.setter
    def motion_blur(self, arg: float, /) -> None: ...

    @property
    def ssao(self) -> bool:
        """Ambient occlusion (perspective cameras)."""

    @ssao.setter
    def ssao(self, arg: bool, /) -> None: ...

    @property
    def ssao_radius(self) -> float: ...

    @ssao_radius.setter
    def ssao_radius(self, arg: float, /) -> None: ...

    @property
    def ssao_intensity(self) -> float: ...

    @ssao_intensity.setter
    def ssao_intensity(self, arg: float, /) -> None: ...

class View:
    """
    A camera of a frame, for Renderer.add_view: split screen, minimaps, mirrors.
    """

    def __init__(self, target: Texture2D | None = None, rect: Vec4 = ..., view: Mat4 = ..., proj: Mat4 = ..., layers: int = 4294967295, sky: bool = True, shadows: bool = True) -> None: ...

    @property
    def target(self) -> Texture2D:
        """From Texture2D.create_render; None = the window."""

    @target.setter
    def target(self, target: Texture2D | None) -> None: ...

    @property
    def rect(self) -> Vec4:
        """x, y, width, height, as fractions from the top left."""

    @rect.setter
    def rect(self, arg: Vec4, /) -> None: ...

    @property
    def view(self) -> Mat4: ...

    @view.setter
    def view(self, arg: Mat4, /) -> None: ...

    @property
    def proj(self) -> Mat4: ...

    @proj.setter
    def proj(self, arg: Mat4, /) -> None: ...

    @property
    def layers(self) -> int:
        """Shows the draws that have one of these bits (Renderer.draw_layers)."""

    @layers.setter
    def layers(self, arg: int, /) -> None: ...

    @property
    def mirrored(self) -> bool:
        """Left and right swapped: set_mirror sets it."""

    @mirrored.setter
    def mirrored(self, arg: bool, /) -> None: ...

    @property
    def sky(self) -> bool: ...

    @sky.setter
    def sky(self, arg: bool, /) -> None: ...

    @property
    def shadows(self) -> bool: ...

    @shadows.setter
    def shadows(self, arg: bool, /) -> None: ...

    def set_split(self, count: int, index: int, rows: bool = False) -> None:
        """
        The part of player index (from 0) of count: columns or, with rows, one above the other; from three on a grid.
        """

    def size(self, app: Application) -> tuple[int, int]:
        """In pixels, for the aspect of the projection."""

    def set_entity(self, app: Application, entity: Entity) -> None:
        """
        The Camera of an entity, with the aspect of the view: set target and rect before.
        """

    def set_mirror(self, eye: Vec3, center: Vec3, right: Vec3, up: Vec3, far: float = 100.0) -> bool:
        """
        What the eye sees in a flat mirror, given by its center and by half its width and half its height as vectors (right x up points to the front). Draw the texture on a flat box of that size: the faces of Mesh.create_cube show a texture upright. False, and nothing changed, if the eye is behind it.
        """

class Water:
    def __init__(self, wave_height: float = 0.15000000596046448, wave_length: float = 9.0, wave_speed: float = 1.0, wave_direction: Vec2 = ..., wave_spread: float = 1.0, color: Vec3 = ..., absorption: Vec3 = ..., refraction: float = 1.0, ripples: float = 1.0, ripple_size: float = 1.5, roughness: float = 0.07999999821186066, reflection: float = 1.0, screen_reflections: bool = True, foam_color: Vec3 = ..., foam: float = 0.25) -> None:
        """
        A surface of water, for Renderer.draw_water: waves that move, what is under it bent and dimmed with the depth, foam where it is shallow, and reflections.
        """

    @property
    def wave_height(self) -> float:
        """From the calm level to the highest crest, in metres. 0: calm."""

    @wave_height.setter
    def wave_height(self, arg: float, /) -> None: ...

    @property
    def wave_length(self) -> float:
        """Of the longest waves, from crest to crest."""

    @wave_length.setter
    def wave_length(self, arg: float, /) -> None: ...

    @property
    def wave_speed(self) -> float:
        """Times that of real waves of these lengths."""

    @wave_speed.setter
    def wave_speed(self, arg: float, /) -> None: ...

    @property
    def wave_direction(self) -> Vec2:
        """Where they go to, in x and z."""

    @wave_direction.setter
    def wave_direction(self, arg: Vec2, /) -> None: ...

    @property
    def wave_spread(self) -> float:
        """0: all of them the same way; 1: up to 60 degrees to the sides."""

    @wave_spread.setter
    def wave_spread(self, arg: float, /) -> None: ...

    @property
    def color(self) -> Vec3:
        """Light that deep water gives back."""

    @color.setter
    def color(self, arg: Vec3, /) -> None: ...

    @property
    def absorption(self) -> Vec3:
        """Of the light of what is under it, lost per metre. 0: like glass."""

    @absorption.setter
    def absorption(self, arg: Vec3, /) -> None: ...

    @property
    def refraction(self) -> float:
        """How much the waves bend what is under it. 0: not at all."""

    @refraction.setter
    def refraction(self, arg: float, /) -> None: ...

    @property
    def ripples(self) -> float:
        """Strength of the small waves that only the light shows."""

    @ripples.setter
    def ripples(self, arg: float, /) -> None: ...

    @property
    def ripple_size(self) -> float:
        """Of the largest of them, in metres."""

    @ripple_size.setter
    def ripple_size(self, arg: float, /) -> None: ...

    @property
    def roughness(self) -> float:
        """Small for a small sharp sun."""

    @roughness.setter
    def roughness(self, arg: float, /) -> None: ...

    @property
    def reflection(self) -> float:
        """How much is mirrored."""

    @reflection.setter
    def reflection(self, arg: float, /) -> None: ...

    @property
    def screen_reflections(self) -> bool:
        """Also what else is in view."""

    @screen_reflections.setter
    def screen_reflections(self, arg: bool, /) -> None: ...

    @property
    def foam_color(self) -> Vec3: ...

    @foam_color.setter
    def foam_color(self, arg: Vec3, /) -> None: ...

    @property
    def foam(self) -> float:
        """Where the water is less deep than this, in metres. 0: none."""

    @foam.setter
    def foam(self, arg: float, /) -> None: ...

    def height_at(self, x: float, z: float, time: float) -> float:
        """
        Above the calm level at x, z in the world: for what floats on it or dives.
        """

    def normal_at(self, x: float, z: float, time: float) -> Vec3: ...

class ReflectionProbe:
    def __init__(self, size: Vec3 = ..., offset: Vec3 = ..., blend: float = 0.5, intensity: float = 1.0, diffuse: float = 0.0, box_projection: bool = True, enabled: bool = True, layers: int = 4294967295) -> None:
        """
        Component: what the place looks like from here, in all directions, for the glTF models, terrain with pbr and water in its box. The picture is taken by itself, and again when the entity moves or revision changes. Give a room a box that ends at the walls; smaller probes cover larger ones.
        """

    @property
    def size(self) -> Vec3:
        """The box is around the entity's Transform."""

    @size.setter
    def size(self, arg: Vec3, /) -> None: ...

    @property
    def offset(self) -> Vec3:
        """From the middle of the box to where the picture is taken."""

    @offset.setter
    def offset(self, arg: Vec3, /) -> None: ...

    @property
    def blend(self) -> float:
        """Outside of the box it fades over this many metres."""

    @blend.setter
    def blend(self, arg: float, /) -> None: ...

    @property
    def intensity(self) -> float: ...

    @intensity.setter
    def intensity(self, arg: float, /) -> None: ...

    @property
    def diffuse(self) -> float:
        """0 to 1: how much it also replaces the ambient light."""

    @diffuse.setter
    def diffuse(self, arg: float, /) -> None: ...

    @property
    def box_projection(self) -> bool:
        """False: as if everything were far away, such as outside."""

    @box_projection.setter
    def box_projection(self, arg: bool, /) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def layers(self) -> int:
        """Of Renderer.draw_layers: what is in the picture. Leave out what moves."""

    @layers.setter
    def layers(self, arg: int, /) -> None: ...

    @property
    def revision(self) -> int:
        """Change it to have the picture taken again."""

    @revision.setter
    def revision(self, arg: int, /) -> None: ...

class ScreenReflections:
    def __init__(self, enabled: bool = True, max_distance: float = 30.0, max_roughness: float = 0.44999998807907104, thickness: float = 0.4000000059604645, intensity: float = 1.0, steps: int = 40) -> None:
        """
        For Renderer.set_screen_reflections. They show the frame before, and only what is in it: a probe or the sky fills in the rest.
        """

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def max_distance(self) -> float:
        """How far away a surface sees something, in metres."""

    @max_distance.setter
    def max_distance(self, arg: float, /) -> None: ...

    @property
    def max_roughness(self) -> float:
        """Rougher surfaces don't have them."""

    @max_roughness.setter
    def max_roughness(self, arg: float, /) -> None: ...

    @property
    def thickness(self) -> float:
        """How far behind something a ray still hits it, in metres."""

    @thickness.setter
    def thickness(self, arg: float, /) -> None: ...

    @property
    def intensity(self) -> float:
        """1: they replace the other reflections."""

    @intensity.setter
    def intensity(self, arg: float, /) -> None: ...

    @property
    def steps(self) -> int:
        """Along each ray, up to 256."""

    @steps.setter
    def steps(self, arg: int, /) -> None: ...

class VolumetricFog:
    def __init__(self, enabled: bool = True, density: float = 0.019999999552965164, color: Vec3 = ..., anisotropy: float = 0.4000000059604645, sun: float = 1.0, local_lights: float = 1.0, ambient: float = 1.0, base_height: float = 0.0, height_falloff: float = 0.0, distance: float = 80.0, noise: float = 0.0, noise_size: float = 8.0, wind: Vec3 = ..., cells: tuple[int, int, int] = (160, 90, 64), samples: int = 2) -> None:
        """
        For Renderer.set_volumetric_fog. Fog with a body: the sun, through its shadows, and the local lights are seen in it as shafts and halos. The fog of Lighting is a colour that grows with distance; both can be on.
        """

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def density(self) -> float:
        """Of the light that is lost in each metre."""

    @density.setter
    def density(self, arg: float, /) -> None: ...

    @property
    def color(self) -> Vec3:
        """Of the light that it sends on; darker: smoke."""

    @color.setter
    def color(self, arg: Vec3, /) -> None: ...

    @property
    def anisotropy(self) -> float:
        """0: to all sides; towards 1: on ahead, a glow around the sun."""

    @anisotropy.setter
    def anisotropy(self, arg: float, /) -> None: ...

    @property
    def sun(self) -> float:
        """How much of the sun is seen in it."""

    @sun.setter
    def sun(self, arg: float, /) -> None: ...

    @property
    def local_lights(self) -> float:
        """How much of the local lights is seen in it."""

    @local_lights.setter
    def local_lights(self, arg: float, /) -> None: ...

    @property
    def ambient(self) -> float:
        """How much of the ambient light is seen in it."""

    @ambient.setter
    def ambient(self, arg: float, /) -> None: ...

    @property
    def base_height(self) -> float:
        """Up to there it is this dense, in metres."""

    @base_height.setter
    def base_height(self, arg: float, /) -> None: ...

    @property
    def height_falloff(self) -> float:
        """Above, times exp(-falloff * metres). 0: the same everywhere."""

    @height_falloff.setter
    def height_falloff(self, arg: float, /) -> None: ...

    @property
    def distance(self) -> float:
        """In metres. What is farther away gets the fog up to there."""

    @distance.setter
    def distance(self, arg: float, /) -> None: ...

    @property
    def noise(self) -> float:
        """Banks of fog. 0: even; 1: with holes."""

    @noise.setter
    def noise(self, arg: float, /) -> None: ...

    @property
    def noise_size(self) -> float:
        """In metres."""

    @noise_size.setter
    def noise_size(self, arg: float, /) -> None: ...

    @property
    def wind(self) -> Vec3:
        """Moves the banks, in metres per second."""

    @wind.setter
    def wind(self, arg: Vec3, /) -> None: ...

    @property
    def cells(self) -> tuple[int, int, int]:
        """Across, up and into the picture."""

    @cells.setter
    def cells(self, arg: tuple[int, int, int], /) -> None: ...

    @property
    def samples(self) -> int:
        """In each cell, up to 16: more for thin shafts."""

    @samples.setter
    def samples(self, arg: int, /) -> None: ...

class Light2D:
    def __init__(self, color: Vec3 = ..., intensity: float = 1.0, range: float = 200.0, height: float = 60.0, inner_angle: float = 180.0, outer_angle: float = 180.0, softness: float = 4.0, casts_shadow: bool = True) -> None:
        """
        A point light, or a spot with outer_angle below 180, for Lighting2D.add_light. In world units: usually pixels.
        """

    @property
    def color(self) -> Vec3: ...

    @color.setter
    def color(self, arg: Vec3, /) -> None: ...

    @property
    def intensity(self) -> float: ...

    @intensity.setter
    def intensity(self, arg: float, /) -> None: ...

    @property
    def range(self) -> float:
        """There it ends."""

    @range.setter
    def range(self, arg: float, /) -> None: ...

    @property
    def height(self) -> float:
        """
        Over the picture. Lower: normal maps are seen more. 0: they don't count.
        """

    @height.setter
    def height(self, arg: float, /) -> None: ...

    @property
    def inner_angle(self) -> float:
        """Spots: degrees from the direction with all the light."""

    @inner_angle.setter
    def inner_angle(self, arg: float, /) -> None: ...

    @property
    def outer_angle(self) -> float:
        """Where the light of spots ends. 180: a point light."""

    @outer_angle.setter
    def outer_angle(self, arg: float, /) -> None: ...

    @property
    def softness(self) -> float:
        """Of the edges of its shadows, in world units."""

    @softness.setter
    def softness(self, arg: float, /) -> None: ...

    @property
    def casts_shadow(self) -> bool: ...

    @casts_shadow.setter
    def casts_shadow(self, arg: bool, /) -> None: ...

class Lighting2D:
    def __init__(self, ambient: Vec3 = ..., depth: float = 16.0) -> None:
        """
        Lights and shadows for 2D games, with y down as in Camera2D. Each frame: clear, add what is there, and Renderer.set_lighting_2d.
        """

    @property
    def ambient(self) -> Vec3:
        """Everywhere, also in shadows."""

    @ambient.setter
    def ambient(self, arg: Vec3, /) -> None: ...

    @property
    def depth(self) -> float:
        """How deep light gets into what stops it."""

    @depth.setter
    def depth(self, arg: float, /) -> None: ...

    def clear(self) -> None:
        """Without lights and shapes."""

    def add_light(self, light: Light2D, position: Vec2, direction: float = 0.0) -> None:
        """
        direction: of spots, in radians; 0 is to the right, and more is clockwise.
        """

    def add_occluder(self, points: _Sequence[Vec2], closed: bool = True) -> None:
        """
        A shape that light doesn't go through: its corners, or those of a line if it isn't closed.
        """

    def add_tiles(self, solid: _Sequence[_Sequence[bool]], tile_size: Vec2, origin: Vec2 = ...) -> None:
        """
        Rows of tiles from the top; those that are True stop light. The first one starts at origin.
        """

    def build(self, min: Vec2, max: Vec2) -> None:
        """
        For light_at without drawing. Renderer.set_lighting_2d does it too, for what is on screen.
        """

    def light_at(self, point: Vec2) -> Vec3:
        """
        The light there, as built, for a surface that faces the camera: is the player in the dark?
        """

def user_data_path(organization: str, application: str) -> str:
    """The folder of the player for saves and settings, created if missing."""

def install_crash_reports(directory: str, application: str = '', max_reports: int = 10, signals: bool = True) -> None:
    """
    As early as possible: when the program dies, for an exception that nobody caught or in native code, a text file is left in directory with the reason, the stack, the last log messages and the notes of the game. signals=False: not for native code, for programs with handlers of their own, like faulthandler.
    """

def remove_crash_reports() -> None: ...

def set_crash_note(key: str, value: str) -> None:
    """
    A line of the report: the level, the seed... Up to 32 keys; an empty value removes one.
    """

def write_crash_report(reason: str) -> str:
    """
    Writes one now, for errors that the game catches. Its path; empty if they aren't installed.
    """

def find_crash_reports(directory: str) -> list[str]:
    """Those in a directory, the newest first, to tell the player about them."""

class TextEffects:
    """
    Behind the letters, in pixels: an outline, and a shadow or, without offset, a glow. Fonts of `mge font` have round outlines and soft shadows.
    """

    def __init__(self, outline: float = 0.0, outline_color: Vec4 = ..., shadow: Vec2 = ..., shadow_softness: float = 0.0, shadow_color: Vec4 = ...) -> None: ...

    @property
    def outline(self) -> float: ...

    @outline.setter
    def outline(self, arg: float, /) -> None: ...

    @property
    def outline_color(self) -> Vec4: ...

    @outline_color.setter
    def outline_color(self, arg: Vec4, /) -> None: ...

    @property
    def shadow(self) -> Vec2: ...

    @shadow.setter
    def shadow(self, arg: Vec2, /) -> None: ...

    @property
    def shadow_softness(self) -> float: ...

    @shadow_softness.setter
    def shadow_softness(self, arg: float, /) -> None: ...

    @property
    def shadow_color(self) -> Vec4: ...

    @shadow_color.setter
    def shadow_color(self, arg: Vec4, /) -> None: ...

class Font:
    """For Renderer.draw_text and Ui.set_font."""

    @staticmethod
    def load(path: str, size: float = 32.0, app: Application | None = None) -> Font:
        """
        "fonts/title.json" is made by `mge font Title.ttf` and is sharp at any size. A .ttf or .otf works, too, for texts of about `size` pixels. Relative to the asset root. Raises EngineError.
        """

    def measure(self, text: str, size: float) -> tuple[float, float]:
        """Width and height of a text of `size` pixels."""

    @property
    def scalable(self) -> bool:
        """Sharp at any size."""

class Video:
    """
    A video file: MPEG-1 with MP2 sound (ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg out.mpg). Its pictures follow its sound.
    """

    @staticmethod
    def open(path: str, loop: bool = False, volume: float = 1.0, paused: bool = False, silent: bool = False, frames_ahead: int = 4, app: Application | None = None) -> Video:
        """
        Relative to the asset root, also in packs. paused: at the first picture, until play(). frames_ahead: decoded in advance. Raises EngineError.
        """

    def update(self, dt: float) -> bool:
        """
        Each frame, in on_update, with the time since the last one. True: there is a new picture.
        """

    @property
    def texture(self) -> Texture2D | None:
        """
        The picture, always the same object. None until the first one is decoded, a few milliseconds after opening it, and in headless apps.
        """

    @property
    def pixels(self) -> bytes:
        """The same as RGBA8, the first row at the top; empty without one."""

    def play(self) -> None:
        """From the start if it had ended."""

    def pause(self) -> None: ...

    def seek(self, seconds: float) -> None: ...

    def close(self) -> None: ...

    @property
    def loop(self) -> bool: ...

    @loop.setter
    def loop(self, arg: bool, /) -> None: ...

    @property
    def volume(self) -> float: ...

    @volume.setter
    def volume(self, arg: float, /) -> None: ...

    @property
    def playing(self) -> bool: ...

    @property
    def ended(self) -> bool:
        """Also when it is closed."""

    @property
    def time(self) -> float:
        """Seconds, for Subtitles.follow."""

    @property
    def seconds(self) -> float:
        """How long it is."""

    @property
    def size(self) -> tuple[int, int]: ...

    @property
    def pixel_aspect(self) -> float:
        """How wide its pixels are for their height; 1 in almost every file."""

    @property
    def frame_rate(self) -> float: ...

    @property
    def has_audio(self) -> bool: ...

class Rig:
    """
    A 2D character made in DragonBones: bones, pictures, meshes, skins and clips. One for all who look like it; each of them is a RigPlayer. Pixels with y down, angles in radians, clockwise.
    """

    @staticmethod
    def load(path: str, armature: str = '') -> Rig:
        """
        hero_ske.json, with hero_tex.json next to it. Relative to the asset root, also in packs. armature: which one of the file; empty: the first. Raises EngineError.
        """

    @staticmethod
    def parse(skeleton: str, atlas: str = '', armature: str = '') -> Rig:
        """
        The two files as text; atlas can be inside the first one. Raises EngineError.
        """

    @property
    def texture(self) -> str:
        """The path of its picture, for Texture2D.load; empty without one."""

    @property
    def clips(self) -> list[str]: ...

    @property
    def skins(self) -> list[str]: ...

    @property
    def slots(self) -> list[str]: ...

    def clip_duration(self, clip: str) -> float:
        """Seconds."""

class RigPlace:
    """Where a rig is drawn, and how."""

    def __init__(self, position: Vec2 = ..., rotation: float = 0.0, scale: Vec2 = ..., tint: Vec4 = ..., nearest: bool = False, normal_map: Texture2D | None = None) -> None:
        """
        position: of the rig's origin, in logical pixels. scale: Vec2(-1, 1) looks the other way.
        """

    @property
    def position(self) -> Vec2: ...

    @position.setter
    def position(self, arg: Vec2, /) -> None: ...

    @property
    def rotation(self) -> float: ...

    @rotation.setter
    def rotation(self, arg: float, /) -> None: ...

    @property
    def scale(self) -> Vec2: ...

    @scale.setter
    def scale(self, arg: Vec2, /) -> None: ...

    @property
    def tint(self) -> Vec4: ...

    @tint.setter
    def tint(self, arg: Vec4, /) -> None: ...

    @property
    def nearest(self) -> bool: ...

    @nearest.setter
    def nearest(self, arg: bool, /) -> None: ...

    @property
    def normal_map(self) -> Texture2D: ...

    @normal_map.setter
    def normal_map(self, arg: Texture2D | None, /) -> None: ...

    def to_local(self, point: Vec2) -> Vec2:
        """From logical pixels to the rig's space, for RigPlayer.set_goal."""

class RigPlayer:
    """One character: its clips play in layers, each blending into the next."""

    def __init__(self, rig: Rig) -> None:
        """Playing the default clip of the file, if any."""

    def update(self, dt: float) -> None:
        """Each frame, with the time since the last one."""

    def play(self, clip: str, layer: int = 0, fade: float = -1.0, speed: float = 1.0, loop: bool | None = None, joint: str = '', restart: bool = False) -> None:
        """
        One that is already playing goes on. layer: above 0, over what the lower ones do, only what the clip moves, until it ends. fade: seconds to blend in; below 0, what the clip says or 0.15. loop: None = what the clip says. joint: only it and those after it. Raises KeyError.
        """

    def stop(self, layer: int = 0, fade: float = 0.15000000596046448) -> None: ...

    def set_speed(self, speed: float, layer: int = 0) -> None: ...

    def set_time(self, seconds: float, layer: int = 0) -> None: ...

    def clip(self, layer: int = 0) -> str | None:
        """The one that is playing, or None."""

    def time(self, layer: int = 0) -> float: ...

    def finished(self, layer: int = 0) -> bool:
        """A one-shot clip at its end, or no clip."""

    def set_skin(self, skin: str) -> None:
        """Seen from the next update on. Raises KeyError."""

    def set_piece(self, slot: str, piece: str | None) -> None:
        """
        Any piece of the rig instead of what the clips show there; "": nothing, None: what the clips show again. Raises KeyError.
        """

    def set_color(self, slot: str, color: Vec4) -> None:
        """On top of the clips' colour (multiplied). Raises KeyError."""

    def set_goal(self, joint: str, target: Vec2, two_bones: bool = False, bend_positive: bool = True, weight: float = 1.0, facing: float = 0.0, max_turn: float = 3.1415927410125732) -> None:
        """
        The joint turns to a point of the rig's space (RigPlace.to_local) in every update, after the clips: a head that looks, an arm that reaches. two_bones: its parent turns too, so that the tip gets there; bend_positive: which way that elbow goes. facing: what looks there, as an angle from the bone; max_turn: how far from where the clips have it. Raises KeyError.
        """

    def clear_goal(self, joint: str) -> None: ...

    @property
    def events(self) -> list[str]:
        """Markers that the clips passed in the last update."""

    def fired(self, event: str) -> bool: ...

    def joint(self, joint: str, place: RigPlace | None = None) -> tuple[Vec2, Vec2]:
        """
        Where it and the far end of its bone are, for what it holds; without place, in the rig's space. Raises KeyError.
        """

class ScoreOrder(enum.Enum):
    HIGHER_IS_BETTER = 0

    LOWER_IS_BETTER = 1

class ScoreView(enum.Enum):
    TOP = 0

    AROUND_PLAYER = 1

    FRIENDS = 2

class OverlayPage(enum.Enum):
    FRIENDS = 0

    ACHIEVEMENTS = 1

    COMMUNITY = 2

    SETTINGS = 3

class ServiceEventKind(enum.Enum):
    ACHIEVEMENT_UNLOCKED = 0

    SCORE_SUBMITTED = 1

    SCORES_RECEIVED = 2

    OVERLAY_SHOWN = 3

    OVERLAY_HIDDEN = 4

class Achievement:
    """For PlatformServices."""

    def __init__(self, id: str, title: str = '', description: str = '', stat: str = '', goal: float = 0.0) -> None:
        """
        id: as in the store. stat: it unlocks by itself when this statistic reaches the goal.
        """

    @property
    def id(self) -> str: ...

    @id.setter
    def id(self, arg: str, /) -> None: ...

    @property
    def title(self) -> str: ...

    @title.setter
    def title(self, arg: str, /) -> None: ...

    @property
    def description(self) -> str: ...

    @description.setter
    def description(self, arg: str, /) -> None: ...

    @property
    def stat(self) -> str: ...

    @stat.setter
    def stat(self, arg: str, /) -> None: ...

    @property
    def goal(self) -> float: ...

    @goal.setter
    def goal(self, arg: float, /) -> None: ...

class ScoreEntry:
    """A line of a leaderboard. rank: from 1."""

    @property
    def rank(self) -> int: ...

    @property
    def score(self) -> int: ...

    @property
    def player(self) -> str: ...

    @property
    def is_self(self) -> bool: ...

class ServiceEvent:
    """
    What PlatformServices tells. name: the achievement or the board; request: what submit_score or request_scores returned; ok: False if it failed; rank: that of the player now, 0 = unknown.
    """

    @property
    def kind(self) -> ServiceEventKind: ...

    @property
    def name(self) -> str: ...

    @property
    def request(self) -> int: ...

    @property
    def ok(self) -> bool: ...

    @property
    def rank(self) -> int: ...

    @property
    def scores(self) -> list[ScoreEntry]: ...

class PlatformServices:
    """
    What a store gives a game: achievements, statistics, leaderboards, files in the cloud, presence and overlay. Behind them is Steam, if the engine was built with its SDK and it is running, or a folder of this machine.
    """

    def __init__(self, directory: str = '', achievements: _Sequence[Achievement] = [], player_name: str = 'Player', language: str = 'en', steam_app_id: int = 0) -> None:
        """
        directory: for the local ones, usually in user_data_path; empty: nothing is kept. achievements: those of the game; none: every id is taken as good. steam_app_id: 0 = Steam isn't tried.
        """

    def close(self) -> None:
        """Saves what is missing."""

    @property
    def backend(self) -> str:
        """'local' or 'steam'."""

    @property
    def has_overlay(self) -> bool:
        """
        It shows its own messages, such as those of achievements; otherwise that is for the game.
        """

    def update(self, dt: float) -> None:
        """Each frame. Collects what has happened and saves what has changed."""

    @property
    def events(self) -> list[ServiceEvent]:
        """Of the last update."""

    @property
    def player_id(self) -> str: ...

    @property
    def player_name(self) -> str:
        """Only the local ones can be told."""

    @player_name.setter
    def player_name(self, arg: str, /) -> None: ...

    @property
    def language(self) -> str:
        """'en', 'es', 'pt-BR'..."""

    def unlock(self, achievement: str) -> None:
        """Raises KeyError."""

    def unlocked(self, achievement: str) -> bool: ...

    def reset_progress(self) -> None:
        """Locks the achievements again and puts the statistics at 0."""

    def stat(self, name: str) -> float:
        """0 if it was never set."""

    def set_stat(self, name: str, value: float) -> None:
        """Raises KeyError."""

    def add_to_stat(self, name: str, by: float = 1.0) -> None:
        """Raises KeyError."""

    def submit_score(self, board: str, score: int, order: ScoreOrder = ScoreOrder.HIGHER_IS_BETTER) -> int:
        """
        Each player has one entry, the best. The number of an event that comes later.
        """

    def request_scores(self, board: str, view: ScoreView = ScoreView.TOP, count: int = 10) -> int:
        """The number of an event that comes later."""

    def write_file(self, name: str, data: bytes) -> None:
        """
        Small files that follow the player to other machines, like 'saves/slot1.sav'. Raises EngineError.
        """

    def read_file(self, name: str) -> bytes | None: ...

    def delete_file(self, name: str) -> bool:
        """False if there is none."""

    @property
    def files(self) -> list[str]: ...

    def set_presence(self, key: str, value: str) -> None:
        """What friends see, by the keys of the store; empty: no more."""

    def open_overlay(self, page: OverlayPage) -> bool:
        """False if there is none."""

    def open_url(self, url: str) -> bool:
        """In the overlay; False if there is none."""

    def sync(self) -> bool:
        """Saves now; update does it, too, in a moment. False if it couldn't."""

def restart_through_steam(app_id: int) -> bool:
    """At the start of the program: True = Steam is starting it again, quit."""

class Mesh:
    @staticmethod
    def create_cube(size: float = 1.0, app: Application | None = None) -> Mesh: ...

    @staticmethod
    def create_sphere(radius: float = 0.5, rings: int = 16, sectors: int = 16, app: Application | None = None) -> Mesh: ...

    @staticmethod
    def create_plane(width: float = 1.0, depth: float = 1.0, app: Application | None = None, columns: int = 1, rows: int = 1) -> Mesh: ...

    @staticmethod
    def create_cylinder(radius: float = 0.5, height: float = 1.0, sectors: int = 16, app: Application | None = None) -> Mesh: ...

    @staticmethod
    def upload(vertices: _Sequence[float], indices: _Sequence[int], app: Application | None = None) -> Mesh: ...

    @staticmethod
    def create_dynamic(app: Application | None = None) -> Mesh:
        """An empty mesh whose shape changes every frame: see update_soft_body."""

    def update_soft_body(self, soft: SoftBody, alpha: float = 1.0, sides: int = 8, smoothing: int = 2, color: Vec4 = ..., uv_scale: Vec2 = ...) -> None:
        """
        Makes of a mesh from create_dynamic the shape of a SoftBody, in world space (draw it with an identity transform), between its last two steps. Once per frame. sides and smoothing (pieces drawn between two particles) are for ropes.
        """

    @property
    def is_alive(self) -> bool: ...

    def destroy(self) -> None: ...

class Texture2D:
    @staticmethod
    def create_rgba(width: int, height: int, pixels: bytes, app: Application | None = None) -> Texture2D: ...

    @staticmethod
    def create_normal_map(width: int, height: int, pixels: bytes, strength: float = 2.0, app: Application | None = None) -> Texture2D:
        """
        The normal map of a picture (RGBA) whose bright parts stand out, strength pixels from black to white.
        """

    @staticmethod
    def create_solid(width: int, height: int, color: Vec4, app: Application | None = None) -> Texture2D: ...

    @staticmethod
    def create_render(width: int, height: int, mipmaps: bool = False, app: Application | None = None) -> Texture2D:
        """
        A texture that views draw into (View.target), for meshes and draw_image. Black until the first frame that draws it; what is drawn into it shows its image of the frame before. mipmaps: for one that is seen from far away.
        """

    @staticmethod
    def load(path: str, app: Application | None = None) -> Texture2D:
        """PNG, JPG, ... or KTX2, relative to the asset root. Raises EngineError."""

    @staticmethod
    def load_async(path: str, app: Application | None = None) -> Texture2D:
        """Returns at once; the texture draws nothing until its state is READY."""

    @property
    def state(self) -> AssetState: ...

    @property
    def is_alive(self) -> bool: ...

    @property
    def width(self) -> int: ...

    @property
    def height(self) -> int: ...

    def destroy(self) -> None: ...

class Lighting:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, sun_dir: Vec3 = ..., sun_color: Vec3 = ..., sun_intensity: float = 1.0, sky_ambient: Vec3 = ..., ground_ambient: Vec3 = ..., fog_color: Vec3 = ..., fog_density: float = 0.0) -> None: ...

    @property
    def sun_dir(self) -> Vec3: ...

    @sun_dir.setter
    def sun_dir(self, arg: Vec3, /) -> None: ...

    @property
    def sun_color(self) -> Vec3: ...

    @sun_color.setter
    def sun_color(self, arg: Vec3, /) -> None: ...

    @property
    def sun_intensity(self) -> float: ...

    @sun_intensity.setter
    def sun_intensity(self, arg: float, /) -> None: ...

    @property
    def sky_ambient(self) -> Vec3: ...

    @sky_ambient.setter
    def sky_ambient(self, arg: Vec3, /) -> None: ...

    @property
    def ground_ambient(self) -> Vec3: ...

    @ground_ambient.setter
    def ground_ambient(self, arg: Vec3, /) -> None: ...

    @property
    def fog_color(self) -> Vec3: ...

    @fog_color.setter
    def fog_color(self, arg: Vec3, /) -> None: ...

    @property
    def fog_density(self) -> float: ...

    @fog_density.setter
    def fog_density(self, arg: float, /) -> None: ...

class Renderer:
    def add_view(self, view: View) -> None:
        """
        In on_render, for this frame: what is drawn in it is drawn once for each view. Without any for the window, the camera of set_camera fills it as always. Views with a target are drawn first, in their order.
        """

    @property
    def draw_layers(self) -> int:
        """
        Bits of the next draw_mesh calls of this frame, for View.layers: 1 at the start of each frame, like models and particles, which are always in 1.
        """

    @draw_layers.setter
    def draw_layers(self, arg: int, /) -> None: ...

    def draw_water(self, mesh: Mesh, water: Water, time: float, model: Mat4 = ...) -> None:
        """
        In on_render, like draw_mesh, but after everything opaque. The mesh is flat, with vertices every metre or so if the waves should be seen: create_plane with columns and rows. time: in seconds, such as app.time.elapsed. What is under it is bent and dimmed only with set_post, also with every effect off.
        """

    def set_screen_reflections(self, settings: ScreenReflections | None) -> None:
        """
        Reflections of what the camera sees, on smooth glTF models and terrain with pbr. None turns them off, as they are at first. They need set_post, also with every effect off.
        """

    def refresh_probes(self) -> None:
        """
        Takes the pictures of all ReflectionProbes again, after the light or the scene changed.
        """

    def set_volumetric_fog(self, settings: VolumetricFog | None) -> None:
        """
        Fog with shafts of light, on everything that is drawn in 3D. None turns it off, as it is at first.
        """

    def draw_sprite(self, texture: Texture2D, position: Vec2, size: Vec2, pivot: Vec2 = ..., rotation: float = 0.0, flip_x: bool = False, flip_y: bool = False, uv_min: Vec2 = ..., uv_max: Vec2 = ..., tint: Vec4 = ..., nearest: bool = False, normal_map: Texture2D | None = None) -> None:
        """
        In on_render, like draw_image. position: of the pivot, in logical pixels. rotation: radians, clockwise. normal_map: for lights, x to the right of the texture and y to its top.
        """

    def set_lighting_2d(self, lighting: Lighting2D, camera: Camera2D | None = None) -> None:
        """
        In on_render, for what draw_rect, draw_sprite... draw in this frame. camera: the one it is drawn through; None: the world is the logical pixels of the window.
        """

    def set_lit(self, lit: bool) -> None:
        """
        False: what is drawn in 2D from here on isn't lit, like a HUD. Each frame begins with True.
        """

    def draw_rig(self, texture: Texture2D, player: RigPlayer, place: RigPlace) -> None:
        """
        In on_render, in the same batches as draw_sprite. texture: the one of Rig.texture.
        """

    def set_post(self, settings: PostSettings | None) -> None:
        """
        Post-processing (off until the first call). None turns every effect off again.
        """

    def reset_history(self) -> None:
        """
        For a cut to another camera or place, before the next frame is drawn: TAA forgets the frames before it and the jump isn't blurred as motion. A camera that turns more than 30 degrees at once does it by itself.
        """

    def set_decal_material(self, name: str, material: DecalMaterial) -> None:
        """Adds a material for the Decal components that name it, or changes it."""

    def draw_terrain(self, terrain: Terrain) -> None:
        """In on_render, like draw_mesh."""

    def set_shadows(self, settings: ShadowSettings | None) -> None:
        """
        Sun shadows, and those of lights with cast_shadow. None turns them off.
        """

    def set_gpu_driven(self, enabled: bool) -> None:
        """
        Lets the GPU decide which meshes and models each camera sees, without those behind others, and draw them with few commands (off by default). Same image, for thousands of draws per frame, best with the same draws in the same order each frame.
        """

    def get_lighting(self) -> Lighting:
        """
        A copy of the lighting used this frame: the one set, or the time of day's with auto_lighting.
        """

    @property
    def sky_enabled(self) -> bool:
        """Draws the sky behind the 3D pass (on by default)."""

    @sky_enabled.setter
    def sky_enabled(self, arg: bool, /) -> None: ...

    @property
    def auto_lighting(self) -> bool:
        """Sun, ambient and fog follow the time of day instead of set_lighting()."""

    @auto_lighting.setter
    def auto_lighting(self, arg: bool, /) -> None: ...

    @property
    def time_of_day(self) -> float:
        """Hour, 0 to 24."""

    @time_of_day.setter
    def time_of_day(self, arg: float, /) -> None: ...

    @property
    def day_length(self) -> float:
        """Seconds per 24 hours; 0 (the default) stops the clock."""

    @day_length.setter
    def day_length(self, arg: float, /) -> None: ...

    def draw_mesh(self, mesh: Mesh, transform: object, tint: Vec4 = ..., texture: Texture2D | None = None) -> None:
        """
        tint multiplies the vertex colours (RGB); a texture (sampled with the mesh's UVs) replaces it. Drawn when on_render ends, after the shadow pass.
        """

    def set_lighting(self, lighting: Lighting) -> None: ...

    def set_camera(self, view: Mat4, proj: Mat4) -> None: ...

    def set_time_of_day(self, hour: float) -> None: ...

    def advance_time(self, hours: float) -> None: ...

    def draw_rect(self, x: float, y: float, w: float, h: float, color: Vec4) -> None: ...

    def draw_rect_outline(self, x: float, y: float, w: float, h: float, color: Vec4, thickness: float = 1.0) -> None: ...

    def draw_line(self, x0: float, y0: float, x1: float, y1: float, color: Vec4, thickness: float = 1.0) -> None: ...

    def draw_text(self, text: str, x: float, y: float, scale: float = 1.0, color: Vec4 = ..., font: Font | None = None, size: float = 0.0, effects: TextEffects | None = None) -> None:
        """
        size: in pixels, instead of scale. font: the built-in 8x8 one without it, which is even with multiples of 8.
        """

    def draw_image(self, texture: Texture2D, x: float, y: float, w: float, h: float, color: Vec4 = ...) -> None: ...

    def create_cube(self, size: float = 1.0) -> Mesh: ...

    def create_sphere(self, radius: float = 0.5, rings: int = 16, sectors: int = 16) -> Mesh: ...

    def create_plane(self, width: float = 1.0, depth: float = 1.0, columns: int = 1, rows: int = 1) -> Mesh:
        """
        columns, rows: how many squares, such as for water with waves (draw_water).
        """

    def create_cylinder(self, radius: float = 0.5, height: float = 1.0, sectors: int = 16) -> Mesh: ...

class SfxPreset(enum.Enum):
    JUMP = 0

    COIN = 1

    HURT = 2

    EXPLOSION = 3

    POWER_UP = 4

    CLICK = 5

JUMP: SfxPreset = SfxPreset.JUMP

COIN: SfxPreset = SfxPreset.COIN

HURT: SfxPreset = SfxPreset.HURT

EXPLOSION: SfxPreset = SfxPreset.EXPLOSION

POWER_UP: SfxPreset = SfxPreset.POWER_UP

CLICK: SfxPreset = SfxPreset.CLICK

class SfxParams:
    def __init__(self) -> None: ...

    @property
    def wave_type(self) -> int: ...

    @wave_type.setter
    def wave_type(self, arg: int, /) -> None: ...

    @property
    def attack_time(self) -> float: ...

    @attack_time.setter
    def attack_time(self, arg: float, /) -> None: ...

    @property
    def sustain_time(self) -> float: ...

    @sustain_time.setter
    def sustain_time(self, arg: float, /) -> None: ...

    @property
    def sustain_punch(self) -> float: ...

    @sustain_punch.setter
    def sustain_punch(self, arg: float, /) -> None: ...

    @property
    def decay_time(self) -> float: ...

    @decay_time.setter
    def decay_time(self, arg: float, /) -> None: ...

    @property
    def start_frequency(self) -> float: ...

    @start_frequency.setter
    def start_frequency(self, arg: float, /) -> None: ...

    @property
    def min_frequency(self) -> float: ...

    @min_frequency.setter
    def min_frequency(self, arg: float, /) -> None: ...

    @property
    def slide(self) -> float: ...

    @slide.setter
    def slide(self, arg: float, /) -> None: ...

    @property
    def delta_slide(self) -> float: ...

    @delta_slide.setter
    def delta_slide(self, arg: float, /) -> None: ...

    @property
    def square_duty(self) -> float: ...

    @square_duty.setter
    def square_duty(self, arg: float, /) -> None: ...

    @property
    def duty_sweep(self) -> float: ...

    @duty_sweep.setter
    def duty_sweep(self, arg: float, /) -> None: ...

    @property
    def vibrato_depth(self) -> float: ...

    @vibrato_depth.setter
    def vibrato_depth(self, arg: float, /) -> None: ...

    @property
    def vibrato_speed(self) -> float: ...

    @vibrato_speed.setter
    def vibrato_speed(self, arg: float, /) -> None: ...

    @property
    def change_amount(self) -> float: ...

    @change_amount.setter
    def change_amount(self, arg: float, /) -> None: ...

    @property
    def change_speed(self) -> float: ...

    @change_speed.setter
    def change_speed(self, arg: float, /) -> None: ...

    @property
    def lp_filter_cutoff(self) -> float: ...

    @lp_filter_cutoff.setter
    def lp_filter_cutoff(self, arg: float, /) -> None: ...

    @property
    def lp_filter_sweep(self) -> float: ...

    @lp_filter_sweep.setter
    def lp_filter_sweep(self, arg: float, /) -> None: ...

    @property
    def lp_filter_resonance(self) -> float: ...

    @lp_filter_resonance.setter
    def lp_filter_resonance(self, arg: float, /) -> None: ...

    @property
    def hp_filter_cutoff(self) -> float: ...

    @hp_filter_cutoff.setter
    def hp_filter_cutoff(self, arg: float, /) -> None: ...

    @property
    def hp_filter_sweep(self) -> float: ...

    @hp_filter_sweep.setter
    def hp_filter_sweep(self, arg: float, /) -> None: ...

    @property
    def phaser_offset(self) -> float: ...

    @phaser_offset.setter
    def phaser_offset(self, arg: float, /) -> None: ...

    @property
    def phaser_sweep(self) -> float: ...

    @phaser_sweep.setter
    def phaser_sweep(self, arg: float, /) -> None: ...

    @property
    def repeat_speed(self) -> float: ...

    @repeat_speed.setter
    def repeat_speed(self, arg: float, /) -> None: ...

class Sample:
    @staticmethod
    def create_sfx(preset: SfxPreset, seed: int = 0, app: Application | None = None) -> Sample: ...

    @staticmethod
    def create_sfx_custom(params: SfxParams, app: Application | None = None) -> Sample: ...

    @staticmethod
    def load_wav(path: str, app: Application | None = None) -> Sample: ...

    @property
    def frame_count(self) -> int: ...

    @property
    def rms(self) -> float: ...

    @property
    def channels(self) -> int: ...

    @property
    def sample_rate(self) -> int: ...

    @property
    def is_alive(self) -> bool: ...

    def destroy(self) -> None: ...

class Audio:
    def play(self, sample: Sample, gain: float = 1.0, pan: float = 0.0) -> int: ...

    def play_sfx(self, preset: SfxPreset, seed: int = 0, gain: float = 1.0) -> int: ...

    def play_song(self, song_name: str, fade_seconds: float = 0.0) -> None: ...

    def stop_song(self, fade_seconds: float = 0.0) -> None: ...

    def set_master_volume(self, volume: float) -> None: ...

    def set_sfx_volume(self, volume: float) -> None: ...

    def set_music_volume(self, volume: float) -> None: ...

    def set_mute(self, mute: bool) -> None: ...

    def create_sfx(self, preset: SfxPreset, seed: int = 0) -> Sample: ...

    def create_sfx_custom(self, params: SfxParams) -> Sample: ...

    def load_wav(self, path: str) -> Sample: ...

class BlockDesc:
    @overload
    def __init__(self) -> None: ...

    @overload
    def __init__(self, name: str = 'block', is_solid: bool = True, is_opaque: bool = True, color: Vec4 = ...) -> None: ...

    @property
    def name(self) -> str: ...

    @name.setter
    def name(self, arg: str, /) -> None: ...

    @property
    def is_solid(self) -> bool: ...

    @is_solid.setter
    def is_solid(self, arg: bool, /) -> None: ...

    @property
    def is_opaque(self) -> bool: ...

    @is_opaque.setter
    def is_opaque(self, arg: bool, /) -> None: ...

    @property
    def color(self) -> Vec4: ...

    @color.setter
    def color(self, arg: Vec4, /) -> None: ...

class BlockRegistry:
    def __init__(self) -> None: ...

    @overload
    def register_block(self, desc: BlockDesc) -> int: ...

    @overload
    def register_block(self, name: str, desc: BlockDesc) -> int: ...

    def name(self, id: int) -> str: ...

    def is_solid(self, id: int) -> bool: ...

    def is_opaque(self, id: int) -> bool: ...

    def find(self, name: str) -> object: ...

    def __len__(self) -> int: ...

    AIR: Final[int] = ...
    """(arg: object, /) -> int"""

class RaycastResult:
    @property
    def hit(self) -> bool: ...

    @property
    def point(self) -> Vec3: ...

    @property
    def block_pos(self) -> tuple: ...

    @property
    def normal(self) -> tuple: ...

    @property
    def distance(self) -> float: ...

    @property
    def block_id(self) -> int: ...

    def __repr__(self) -> str: ...

class VoxelWorld:
    def __init__(self, registry: BlockRegistry | None = None, generator: object | None = None) -> None: ...

    def get_block(self, x: int, y: int, z: int) -> int: ...

    def set_block(self, x: int, y: int, z: int, block_id: int) -> bool: ...

    def load_chunk(self, cx: int, cy: int, cz: int) -> None: ...

    def is_chunk_loaded(self, cx: int, cy: int, cz: int) -> bool: ...

    def raycast(self, origin: Vec3, direction: Vec3, max_dist: float = 50.0) -> RaycastResult: ...

class Localization:
    """Localized strings from CSV tables (key,en,es,...), with CLDR plurals"""

    def __init__(self) -> None: ...

    def load_csv(self, csv: str) -> None:
        """
        Adds the CSV's languages and keys (later loads override); raises EngineError when malformed
        """

    def load_csv_file(self, path: str) -> None:
        """
        Loads a CSV under the asset root (or an absolute path); asset packs first
        """

    def set_language(self, language: str) -> None: ...

    def language(self) -> str: ...

    def tr(self, key: str) -> str:
        """Text in the current language, else the fallback language, else the key"""

    def tr_plural(self, key: str, count: int) -> str:
        """key.one / key.few / key.other... for count; {n} is replaced by count"""

class DialogueStep(enum.Enum):
    Line = 0

    Options = 1

    Command = 2

    End = 3

class Dialogue:
    """A parsed Yarn script (subset, ADR 0009) and its runner"""

    def __init__(self, script: str) -> None:
        """Parses a script; raises EngineError ('line N: ...') on a syntax error"""

    @staticmethod
    def load(path: str) -> Dialogue:
        """Parses a script file under the asset root"""

    def has_node(self, node: str) -> bool: ...

    def start(self, node: str) -> bool:
        """Starts at a node (variables are kept)"""

    def advance(self) -> DialogueStep: ...

    def current_step(self) -> DialogueStep: ...

    @property
    def running(self) -> bool: ...

    @property
    def current_node(self) -> str: ...

    def line_text(self) -> str: ...

    def line_speaker(self) -> str:
        """Empty for narration"""

    def line_id(self) -> str:
        """From #line:id, or empty"""

    def line_tags(self) -> list[str]: ...

    def option_count(self) -> int: ...

    def option_text(self, index: int) -> str: ...

    def option_available(self, index: int) -> bool:
        """False when the option's <<if>> failed"""

    def options(self) -> list[str]: ...

    def choose(self, index: int) -> None:
        """Picks an option, then call advance()"""

    def command_name(self) -> str: ...

    def command_arg_count(self) -> int: ...

    def command_arg(self, index: int) -> str: ...

    def command_args(self) -> list[str]: ...

    def set_number(self, variable: str, value: float) -> None: ...

    def set_bool(self, variable: str, value: bool) -> None: ...

    def set_string(self, variable: str, value: str) -> None: ...

    def get_number(self, variable: str) -> float: ...

    def get_bool(self, variable: str) -> bool: ...

    def get_string(self, variable: str) -> str: ...

    def visit_count(self, node: str) -> int: ...

    def set_localization(self, localization: object | None) -> None:
        """
        Looks #line:id lines and options up in a Localization (None turns it off)
        """

    def save(self) -> str:
        """Mid-conversation state as JSON"""

    def restore(self, state: str) -> bool:
        """
        Restores save(); False (state unchanged) when it does not match the script
        """

class Ease(enum.Enum):
    LINEAR = 0

    IN_QUAD = 1

    OUT_QUAD = 2

    IN_OUT_QUAD = 3

    IN_CUBIC = 4

    OUT_CUBIC = 5

    IN_OUT_CUBIC = 6

    IN_SINE = 7

    OUT_SINE = 8

    IN_OUT_SINE = 9

    IN_EXPO = 10

    OUT_EXPO = 11

    IN_OUT_EXPO = 12

    IN_BACK = 13

    OUT_BACK = 14

    IN_OUT_BACK = 15

    IN_ELASTIC = 16

    OUT_ELASTIC = 17

    IN_BOUNCE = 18

    OUT_BOUNCE = 19

    IN_OUT_BOUNCE = 20

def ease(curve: Ease, t: float) -> float:
    """Applies an easing curve to t (clamped to [0, 1])."""

class Sequence:
    def __init__(self, app: object | None = None) -> None:
        """
        With an app, it advances every frame after on_update; without one, call update(dt).
        """

    def wait(self, seconds: float) -> Sequence: ...

    def call(self, fn: object) -> Sequence: ...

    def during(self, seconds: float, fn: object) -> Sequence:
        """Calls fn(t) every frame for `seconds`, t going from 0 to 1."""

    def wait_until(self, condition: object) -> Sequence: ...

    def set_loop(self, loop: bool) -> Sequence: ...

    def play(self) -> None: ...

    def stop(self) -> None: ...

    def update(self, dt: float) -> bool:
        """
        Advances by dt (only needed without an app); returns True while it is playing.
        """

    @property
    def finished(self) -> bool: ...

    @property
    def playing(self) -> bool: ...

class ThirdPersonConfig:
    def __init__(self) -> None: ...

    @property
    def pivot_offset(self) -> Vec3: ...

    @pivot_offset.setter
    def pivot_offset(self, arg: Vec3, /) -> None: ...

    @property
    def shoulder_offset(self) -> Vec3: ...

    @shoulder_offset.setter
    def shoulder_offset(self, arg: Vec3, /) -> None: ...

    @property
    def distance(self) -> float: ...

    @distance.setter
    def distance(self, arg: float, /) -> None: ...

    @property
    def min_distance(self) -> float: ...

    @min_distance.setter
    def min_distance(self, arg: float, /) -> None: ...

    @property
    def max_distance(self) -> float: ...

    @max_distance.setter
    def max_distance(self, arg: float, /) -> None: ...

    @property
    def min_pitch(self) -> float: ...

    @min_pitch.setter
    def min_pitch(self, arg: float, /) -> None: ...

    @property
    def max_pitch(self) -> float: ...

    @max_pitch.setter
    def max_pitch(self, arg: float, /) -> None: ...

    @property
    def sensitivity(self) -> float: ...

    @sensitivity.setter
    def sensitivity(self, arg: float, /) -> None: ...

    @property
    def zoom_speed(self) -> float: ...

    @zoom_speed.setter
    def zoom_speed(self, arg: float, /) -> None: ...

    @property
    def invert_y(self) -> bool: ...

    @invert_y.setter
    def invert_y(self, arg: bool, /) -> None: ...

    @property
    def follow_smoothing(self) -> float: ...

    @follow_smoothing.setter
    def follow_smoothing(self, arg: float, /) -> None: ...

    @property
    def rotation_smoothing(self) -> float: ...

    @rotation_smoothing.setter
    def rotation_smoothing(self, arg: float, /) -> None: ...

    @property
    def zoom_smoothing(self) -> float: ...

    @zoom_smoothing.setter
    def zoom_smoothing(self, arg: float, /) -> None: ...

class ThirdPersonCamera:
    def __init__(self, config: ThirdPersonConfig = ..., yaw_degrees: float = -90.0, pitch_degrees: float = -15.0) -> None:
        """Orbit camera following a target; yaw -90 looks towards -Z."""

    def update(self, dt: float, target: Vec3, look_x: float = 0.0, look_y: float = 0.0, zoom: float = 0.0) -> None:
        """
        Follows target with look deltas (e.g. mouse pixels) and zoom (+ in); dt <= 0 freezes it.
        """

    def snap(self, target: Vec3) -> None: ...

    @property
    def position(self) -> Vec3: ...

    @property
    def look_direction(self) -> Vec3: ...

    @property
    def yaw(self) -> float: ...

    @property
    def pitch(self) -> float: ...

    def flat_forward(self) -> Vec3:
        """Horizontal forward on XZ (move the character relative to the view)."""

    def right(self) -> Vec3: ...

    def view(self) -> Mat4:
        """The view matrix."""

    def apply(self, app: Application, entity: Entity | None = None) -> None:
        """
        Sets the app's view matrix (and a 60° projection if none was set); optionally writes an entity's Transform.
        """

    def set_angles(self, yaw_degrees: float, pitch_degrees: float) -> None: ...

    def set_distance(self, distance: float) -> None: ...

    @property
    def config(self) -> ThirdPersonConfig: ...

    @config.setter
    def config(self, arg: ThirdPersonConfig, /) -> None: ...

class ChaseConfig:
    def __init__(self) -> None: ...

    @property
    def distance(self) -> float:
        """Behind the target."""

    @distance.setter
    def distance(self, arg: float, /) -> None: ...

    @property
    def height(self) -> float:
        """Over it."""

    @height.setter
    def height(self, arg: float, /) -> None: ...

    @property
    def look_height(self) -> float:
        """Of the point it looks at, over the target."""

    @look_height.setter
    def look_height(self, arg: float, /) -> None: ...

    @property
    def look_ahead(self) -> float:
        """And how far in front of it."""

    @look_ahead.setter
    def look_ahead(self, arg: float, /) -> None: ...

    @property
    def turn_smoothing(self) -> float:
        """1/s; <= 0 snaps."""

    @turn_smoothing.setter
    def turn_smoothing(self, arg: float, /) -> None: ...

    @property
    def height_smoothing(self) -> float:
        """1/s: less = bumps are seen less."""

    @height_smoothing.setter
    def height_smoothing(self, arg: float, /) -> None: ...

    @property
    def follow_velocity(self) -> float:
        """0 = looks where the target points, 1 = where it goes."""

    @follow_velocity.setter
    def follow_velocity(self, arg: float, /) -> None: ...

    @property
    def slope(self) -> float:
        """How much it goes along with hills, 0..1."""

    @slope.setter
    def slope(self, arg: float, /) -> None: ...

    @property
    def fov(self) -> float:
        """Degrees, vertical."""

    @fov.setter
    def fov(self, arg: float, /) -> None: ...

    @property
    def fast_fov(self) -> float:
        """At fast_speed."""

    @fast_fov.setter
    def fast_fov(self, arg: float, /) -> None: ...

    @property
    def fast_distance(self) -> float:
        """Farther at fast_speed."""

    @fast_distance.setter
    def fast_distance(self, arg: float, /) -> None: ...

    @property
    def fast_speed(self) -> float:
        """m/s."""

    @fast_speed.setter
    def fast_speed(self, arg: float, /) -> None: ...

    @property
    def speed_smoothing(self) -> float: ...

    @speed_smoothing.setter
    def speed_smoothing(self, arg: float, /) -> None: ...

class ChaseCamera:
    def __init__(self, config: ChaseConfig = ...) -> None:
        """
        Follows a vehicle from behind: it turns after it with some delay, and sees farther the faster it goes.
        """

    def update(self, dt: float, position: Vec3, rotation: Quat, velocity: Vec3) -> None:
        """Follows a target that points to its local -z; dt <= 0 freezes it."""

    def snap(self, position: Vec3, rotation: Quat) -> None:
        """Behind the target at once."""

    @property
    def look_back(self) -> bool:
        """Looks at the target from the front, to see what comes behind."""

    @look_back.setter
    def look_back(self, arg: bool, /) -> None: ...

    @property
    def position(self) -> Vec3: ...

    @property
    def look_direction(self) -> Vec3: ...

    @property
    def fov(self) -> float:
        """Degrees, vertical."""

    def view(self) -> Mat4:
        """The view matrix."""

    def apply(self, app: Application, entity: Entity | None = None) -> None:
        """
        Sets the app's view matrix and a perspective with its field of view; optionally writes an entity's Transform.
        """

    @property
    def config(self) -> ChaseConfig: ...

    @config.setter
    def config(self, arg: ChaseConfig, /) -> None: ...

class Spline:
    """
    A smooth way through points, for cameras, trains or patrols, measured in metres: whatever goes along it has the speed that it wants.
    """

    def __init__(self, points: _Sequence[Vec3], closed: bool = False) -> None: ...

    @property
    def length(self) -> float: ...

    @property
    def closed(self) -> bool: ...

    def at(self, distance: float) -> Vec3:
        """
        `distance` from the start: beyond the ends, the ends; if it's closed, round and round.
        """

    def direction(self, distance: float) -> Vec3:
        """Where it goes there, of length 1."""

    def nearest(self, point: Vec3) -> float:
        """The distance of its place closest to a point."""

class CameraNoise:
    """
    A camera in the hands of somebody. A function of the time: a replay gives the same picture.
    """

    def __init__(self, degrees: float = 0.0, metres: float = 0.0, hertz: float = 0.5, seed: int = 0) -> None: ...

    @staticmethod
    def handheld(strength: float = 1.0, seed: int = 0) -> CameraNoise:
        """strength 1: a calm person. 3: somebody who runs."""

    @property
    def degrees(self) -> float:
        """As far as it turns, more or less."""

    @degrees.setter
    def degrees(self, arg: float, /) -> None: ...

    @property
    def metres(self) -> float:
        """As far as it moves."""

    @metres.setter
    def metres(self, arg: float, /) -> None: ...

    @property
    def hertz(self) -> float:
        """How often it goes from one side to the other."""

    @hertz.setter
    def hertz(self, arg: float, /) -> None: ...

    @property
    def seed(self) -> int:
        """Each one moves in its own way."""

    @seed.setter
    def seed(self, arg: int, /) -> None: ...

    def apply(self, seconds: float, position: Vec3, rotation: Quat) -> tuple[Vec3, Quat]:
        """
        The position and the rotation of a camera with it, to draw: don't keep them for the next frame.
        """

def apply_camera_shake(position: Vec3, rotation: Quat, strength: float, seconds: float, duration: float = 0.6000000238418579, seed: int = 0) -> tuple[Vec3, Quat]:
    """
    The position and the rotation of a camera after a blow. strength 1: an explosion near by. seconds: since it; it's over after `duration`.
    """

class Camera2D:
    def __init__(self, viewport_width: float = 1280.0, viewport_height: float = 720.0) -> None:
        """
        2D camera in world units: position = view centre, zoom = screen pixels per unit, y down.
        """

    @property
    def position(self) -> Vec2: ...

    @position.setter
    def position(self, arg: Vec2, /) -> None: ...

    @property
    def zoom(self) -> float: ...

    @zoom.setter
    def zoom(self, arg: float, /) -> None: ...

    @property
    def rotation(self) -> float: ...

    @rotation.setter
    def rotation(self, arg: float, /) -> None: ...

    @property
    def viewport(self) -> Vec2: ...

    @viewport.setter
    def viewport(self, arg: Vec2, /) -> None: ...

    @property
    def deadzone_half_size(self) -> Vec2: ...

    @deadzone_half_size.setter
    def deadzone_half_size(self, arg: Vec2, /) -> None: ...

    @property
    def follow_half_life(self) -> float: ...

    @follow_half_life.setter
    def follow_half_life(self, arg: float, /) -> None: ...

    @property
    def pixel_perfect(self) -> bool: ...

    @pixel_perfect.setter
    def pixel_perfect(self, arg: bool, /) -> None: ...

    def set_viewport(self, width: float, height: float) -> None: ...

    def set_follow(self, deadzone_half_width: float, deadzone_half_height: float, half_life: float) -> None:
        """
        follow() moves only when the target leaves the deadzone, then catches up (0 = snap).
        """

    def set_bounds(self, enabled: bool, min_x: float = 0.0, min_y: float = 0.0, max_x: float = 0.0, max_y: float = 0.0) -> None: ...

    def follow(self, target: Vec2, dt: float) -> None: ...

    def shake(self, intensity: float, duration: float, seed: int = 1) -> None: ...

    def update(self, dt: float) -> None:
        """Advances the shake."""

    @property
    def shaking(self) -> bool: ...

    def world_to_screen(self, point: Vec2) -> Vec2: ...

    def screen_to_world(self, point: Vec2) -> Vec2: ...

class NavRaycastHit:
    @property
    def hit(self) -> bool: ...

    @property
    def fraction(self) -> float: ...

    @property
    def position(self) -> Vec3: ...

class NavPath:
    @property
    def points(self) -> list[Vec3]: ...

    @property
    def links(self) -> list[int]:
        """Off-mesh link taken to reach each point, or -1."""

    @property
    def found(self) -> bool: ...

    @property
    def length(self) -> float: ...

    def __len__(self) -> int: ...

class NavMesh:
    def __init__(self, positions: _Sequence[Vec3], indices: _Sequence[int], max_slope_degrees: float = 45.0) -> None:
        """
        Builds a navmesh from a triangle list (Y up, counter-clockwise front faces).
        """

    @property
    def triangle_count(self) -> int: ...

    @property
    def region_count(self) -> int: ...

    def add_link(self, start: Vec3, end: Vec3, bidirectional: bool = False, cost: float = -1.0, user_id: int = 0, max_snap_distance: float = 1.0) -> int:
        """
        Off-mesh link (jump, ladder, teleport); cost < 0 = straight-line distance. Returns its index, or -1 when an end is off the mesh.
        """

    def find_path(self, start: Vec3, end: Vec3, max_snap_distance: float = 2.0, max_expanded: int = 65536, shortcut: bool = True) -> NavPath: ...

    def raycast(self, start: Vec3, end: Vec3, max_snap_distance: float = 1.0) -> NavRaycastHit:
        """
        Straight line over the surface; hit = it left the mesh (wall or drop) before end.
        """

    def find_nearest(self, point: Vec3, max_distance: float) -> Vec3 | None:
        """Closest walkable point within max_distance, or None."""

def find_grid_path(width: int, height: int, costs: _Sequence[float], start: tuple[int, int], goal: tuple[int, int], allow_diagonal: bool = True, cut_corners: bool = False, max_expanded: int = 100000, uniform_cost: bool = False) -> list[tuple[int, int]]:
    """
    A* on a grid of costs (row-major costs[y * width + x]; <= 0 blocked). Returns [(x, y), …] with start and goal, or [] when there is no path. uniform_cost: free cells all cost 1, whatever their cost; much faster around large obstacles (Jump Point Search).
    """

class FlowField:
    def __init__(self, width: int, height: int, costs: _Sequence[float], goals: _Sequence[tuple[int, int]], allow_diagonal: bool = True, cut_corners: bool = False, max_expanded: int = 100000) -> None:
        """Flow field towards the nearest goal, same cost grid as find_grid_path."""

    def distance(self, x: int, y: int) -> float:
        """Path cost to the nearest goal; inf when blocked, outside or cut off."""

    def next(self, x: int, y: int) -> tuple[int, int] | None:
        """The next cell towards the goal, or None at a goal or when unreachable."""

    def direction(self, x: int, y: int) -> Vec2:
        """Unit direction towards the goal at a cell (0, 0 when unreachable)."""

    def sample(self, x: float, y: float) -> Vec2:
        """Smooth direction at a position in cell units."""

class GridHierarchy:
    """
    A large grid that many paths are searched on: 1024 x 1024 cells in a fraction of the time of find_grid_path. The paths are at most a few percent longer.
    """

    def __init__(self, width: int, height: int, costs: _Sequence[float], chunk_size: int = 32, allow_diagonal: bool = True, cut_corners: bool = False) -> None:
        """
        costs: as for find_grid_path, but the free cells should cost 1 or more. chunk_size: 8 to 64.
        """

    def set_cost(self, cell: tuple[int, int], cost: float) -> None:
        """Something was built or torn down. Takes effect with the next update()."""

    def update(self) -> None:
        """Looks again at the chunks around the changes."""

    def find_path(self, start: tuple[int, int], goal: tuple[int, int]) -> list[tuple[int, int]]:
        """As find_grid_path: [(x, y), …], or [] without a way."""

    def connected(self, a: tuple[int, int], b: tuple[int, int]) -> bool:
        """Whether there is a way. Costs next to nothing."""

class NavVolume:
    """
    The free space of a box of cells, for what flies or swims. Outside of the box all is solid.
    """

    @overload
    def __init__(self, size: tuple[int, int, int], solid: bytes = ..., origin: Vec3 = ..., cell_size: float = 1.0, agent_radius: float = 0.0) -> None:
        """
        size: 1 to 1024 cells along each side. solid[(z * size_y + y) * size_x + x]: not 0 where a cell is solid, as bytes (numpy: array.tobytes()) or a list; without it all is free. Agents stay agent_radius away from what is solid.
        """

    @overload
    def __init__(self, size: tuple[int, int, int], solid: _Sequence[int], origin: Vec3 = ..., cell_size: float = 1.0, agent_radius: float = 0.0) -> None: ...

    @staticmethod
    def from_triangles(size: tuple[int, int, int], positions: _Sequence[Vec3], indices: _Sequence[int], origin: Vec3 = ..., cell_size: float = 1.0, agent_radius: float = 0.0) -> NavVolume:
        """The cells that the triangles touch are solid."""

    def set_solid(self, cell: tuple[int, int, int], solid: bool) -> None:
        """Takes effect with the next update()."""

    def update(self) -> None:
        """Looks again at the parts around the changes."""

    def is_free(self, point: Vec3) -> bool:
        """Whether an agent can be there."""

    def find_path(self, start: Vec3, end: Vec3, max_snap_distance: float = 2.0, max_expanded: int = 65536, shortcut: bool = True) -> NavPath:
        """As NavMesh.find_path."""

    def raycast(self, start: Vec3, end: Vec3) -> NavRaycastHit:
        """A straight flight; hit = something is in the way."""

class FloatingOrigin:
    def __init__(self, threshold: float = 512.0, granularity: float = 64.0) -> None:
        """
        World position = origin (double) + local (float). Rebases when the focus is farther than threshold; the origin snaps to granularity.
        """

    def update(self, focus: Vec3, world: World | None = None) -> Vec3 | None:
        """
        Moves the origin when focus (local) passed the threshold, shifting the world's root Transforms. Returns the shift to subtract from your own local positions, or None.
        """

    @property
    def origin(self) -> tuple[float, float, float]:
        """The origin's world position as (x, y, z) doubles."""

    def to_world(self, local: Vec3) -> tuple[float, float, float]:
        """Local position -> world (x, y, z) doubles."""

    def to_local(self, world: tuple[float, float, float]) -> Vec3:
        """World (x, y, z) -> local Vec3."""

    @property
    def rebase_count(self) -> int: ...

class CellStreamer:
    def __init__(self, world: World, origin: FloatingOrigin, loader: Callable, cell_size: float = 256.0, load_radius: float = 512.0, unload_radius: float = 640.0, vertical: bool = False, max_loads_per_update: int = 4) -> None:
        """
        Streams scene cells around a focus. loader(x, y, z) returns the cell's scene (JSON text or a dict, positions relative to the cell's minimum corner) or None for an empty cell.
        """

    def update(self, focus: Vec3) -> None:
        """
        Unloads distant cells and loads up to max_loads_per_update new ones around focus (local); they appear in the world on the next update.
        """

    def flush(self, focus: Vec3) -> None:
        """Loads every cell wanted around focus now (loading screens, teleports)."""

    def cell_entities(self, x: int, y: int, z: int) -> list[Entity] | None:
        """Entities of a resident cell, or None when it isn't resident."""

    @property
    def resident_count(self) -> int: ...

    @property
    def entity_count(self) -> int: ...

class ModelInstance:
    """
    One copy of a Model in the world. Its nodes follow the Transform of `entity`; destroying that entity removes the instance.
    """

    @property
    def entity(self) -> Entity:
        """The root entity: move its Transform."""

    @property
    def is_alive(self) -> bool: ...

    def find_node(self, name: str) -> Entity | None:
        """The entity of a named node, or None."""

    def play(self, clip: int | str, loop: bool = True, speed: float = 1.0) -> None:
        """
        Plays a clip (index or name) on every skinned or morphed node; replaces an animator.
        """

    def stop(self) -> None:
        """Stops the clip and keeps the current pose."""

    @property
    def animation_time(self) -> float:
        """Seconds played by play()."""

    def attach(self, controller: AnimatorController) -> None:
        """
        Runs a copy of the controller on the instance; replaces a playing clip.
        """

    def set_float(self, name: str, value: float) -> None: ...

    def set_bool(self, name: str, value: bool) -> None: ...

    def set_trigger(self, name: str) -> None: ...

    @property
    def state(self) -> int:
        """Index of the animator's current state, -1 without an animator."""

    @property
    def state_name(self) -> str | None: ...

    @property
    def normalized_time(self) -> float:
        """0 to 1 within the state."""

    @property
    def events(self) -> list[str]:
        """Names of the events of the last step (valid until the next frame)."""

    def destroy(self) -> None: ...

    def clear_overlay(self) -> None:
        """
        The overlay_* calls stay until this one: each frame, clear and say again where each clip is.
        """

    def overlay_clip(self, clip: str, time: float, loop: bool = True, weight: float = 1.0, joint: str = '', blend: LayerBlend = LayerBlend.REPLACE) -> None:
        """
        A clip over the animation, now at `time` seconds. joint: only this one and those below.
        """

    def overlay_morph(self, target: str, value: float, weight: float = 1.0) -> None:
        """A morph target."""

    def overlay_turn(self, joint: str, degrees: Vec3) -> None:
        """
        Turns a joint a little more, around the axes of the character: x nods, y turns, z tilts.
        """

    def load_gestures(self, path: str) -> None:
        """
        Adds those of a .gestures.json, relative to the asset root, also in packs. Raises EngineError.
        """

    def parse_gestures(self, json: str) -> None:
        """The same from its text."""

    def basic_gestures(self, head: str, shoulder_left: str = '', shoulder_right: str = '') -> None:
        """
        For any skeleton: 'nod', 'shake' and 'tilt' with the head, 'shrug' with the shoulders.
        """

    def gesture(self, name: str, weight: float = 1.0, start: float = 0.0) -> None:
        """
        A short movement over whatever it is doing. start: seconds of it that have passed. Raises KeyError.
        """

    def stop_gesture(self, name: str = '') -> None:
        """Without a name: all of them."""

    def is_gesturing(self, name: str = '') -> bool:
        """Without a name: any of them."""

    def load_face(self, path: str) -> None:
        """
        What its face has, and the shapes of its mouth: a .face.json, relative to the asset root, also in packs. Raises EngineError.
        """

    def parse_face(self, json: str) -> None:
        """The same from its text."""

    def face_from_model(self) -> None:
        """
        From its morph targets, with the names of ARKit or Oculus. Raises EngineError.
        """

    def feel(self, emotion: str = '', intensity: float = 1.0, seconds: float = 0.3499999940395355) -> None:
        """
        Goes there from what it feels now. Without one: no emotion. Raises KeyError.
        """

    def emotion(self, name: str) -> float:
        """How much of it, now."""

    def blink(self) -> None: ...

    @property
    def lids(self) -> float:
        """1: closed."""

    def look(self, left: float, up: float) -> None:
        """The eyes, in degrees."""

    def set_idle_face(self, blink_every: float = 3.799999952316284, glance_every: float = 1.100000023841858, glance_degrees: float = 2.5, seed: int = 0) -> None:
        """
        Blinks and small jumps of the eyes: seconds between them, more or less; 0: none. seed: 0 = another one for each character.
        """

    def set_attention(self, head: str = '') -> None:
        """
        It can look at things: the eyes first, then the head, and the back a little. head: the joint; without it, the one whose name ends in 'head', and if there is none only the eyes look. Raises KeyError.
        """

    def look_at(self, name: str, target: Entity | None = None, point: Vec3 | None = None, priority: float = 0.0, weight: float = 1.0) -> None:
        """
        It looks at the target with the highest priority that it can see without turning around. name: who wants it; each one has one target, so call it again to change it. target: an entity, in its eyes if it has an attention, too, or at `point` from it, in its axes; without one, at `point` in the world.
        """

    def look_away(self, name: str = '') -> None:
        """Forgets that target. Without a name: all of them."""

    @property
    def attention_target(self) -> str | None:
        """The name of the one that it looks at now, or None."""

    @property
    def attention_gaze(self) -> tuple[Vec2, Vec2, float]:
        """
        (head, eyes, weight): where they want to be now, in degrees to its left and up, and how much of the head's (0: what the animation says).
        """

    def set_attention_joint(self, joint: str, share: float, sides: float, up: float) -> None:
        """
        How much a joint turns: its share of what is left to turn, against those after it, and its limit in degrees to the sides, and up or down. share 0: it doesn't. Raises KeyError.
        """

    @property
    def attention_settings(self) -> AttentionSettings:
        """
        A copy: change it and assign it. Raises EngineError before set_attention or look_at.
        """

    @attention_settings.setter
    def attention_settings(self, arg: AttentionSettings, /) -> None: ...

    def add_spring(self, joint: str, chain: SpringChain = ...) -> None:
        """
        This joint and all those below it move by themselves: hair, tails, ears, skirts. Again: changes it. Raises KeyError.
        """

    def add_springs(self, name: str, chain: SpringChain = ...) -> int:
        """
        One for each of the highest joints whose names have this in them, such as 'hair'. Returns how many.
        """

    def add_spring_collider(self, a: Vec3, radius: float, b: Vec3 | None = None, joint: str = '') -> None:
        """
        A part of the body that they don't go through: a sphere at a, or a capsule from a to b, in the axes of the joint, or of the model. Raises KeyError.
        """

    def add_spring_bone_collider(self, start: str, end: str, radius: float) -> None:
        """
        The same from a joint to another, such as 'neck' and 'head'. Raises KeyError.
        """

    def set_springs(self, wind: Vec3 = ..., strength: float = 1.0) -> None:
        """
        wind: metres per second, in the world. strength 0: what the animation says. Raises EngineError.
        """

    def reset_springs(self) -> None:
        """Again from the animation: at a cut."""

    def clear_springs(self) -> None:
        """No springs anymore."""

    def joint(self, name: str) -> Transform | None:
        """
        Where it is in the world, as it was last drawn: for what it holds. None: it has no such joint, or hasn't moved yet.
        """

    def speak(self, track: VisemeTrack, start: float = 0.0) -> None:
        """Moves the mouth. start: seconds of it that have passed."""

    def follow_voice(self, seconds: float) -> None:
        """
        Each frame, with the time of the audio, so that they don't drift apart.
        """

    def voice_level(self, level: float) -> None:
        """
        Without a track: the mouth opens with the loudness of the voice, 0 to 1. Each frame.
        """

    def stop_speaking(self) -> None: ...

    @property
    def is_speaking(self) -> bool: ...

    def viseme(self, name: str) -> float:
        """How much of it ('PP', 'aa'...), now."""

    def set_staging(self, idle: str = '', root: str = '') -> None:
        """
        It can go to marks. idle: a clip for when it stands; without it, its animation goes on. root: the joint that takes the body with it in the clips; without it, the first one. Raises KeyError.
        """

    def set_gait(self, name: str, clip: str = '', speed: float = 0.0) -> None:
        """
        A way to walk; 'walk' is the usual one. clip: of both steps. speed: metres per second; 0: that of the clip, if its root moves, or 1.4.
        """

    def set_staging_pose(self, name: str, enter: str = '', loop: str = '', exit: str = '', approach: float = -1.0) -> None:
        """
        Something it does at a mark, such as 'sit'. Clips: to get there, meanwhile, and to leave; without enter or exit, the other one backwards. approach: metres in front of the mark, from where it enters; < 0: as far as the clip goes, or 0.45.
        """

    def walk_to_mark(self, stage: StageSet, mark: str, gait: str = 'walk', seconds: float = 0.0) -> None:
        """
        Goes there, instead of what it was doing: it leaves its pose, turns, walks, and takes the pose of the mark. seconds: to be there after them; 0: as long as it takes. Raises KeyError, or EngineError when there is no way.
        """

    def walk_to(self, point: Vec3, stage: StageSet | None = None, yaw: float | None = None, short_of: float = 0.0, gait: str = 'walk', seconds: float = 0.0) -> None:
        """
        The same to a point. yaw: how it stands there; None: as it arrives. short_of: metres before the point, to go to somebody and not into them.
        """

    def turn_to(self, point: Vec3, seconds: float = 0.0) -> None:
        """On the spot. seconds 0: as long as it takes."""

    def stand(self) -> None:
        """Leaves its pose."""

    def place_at_mark(self, stage: StageSet, mark: str) -> None:
        """It is there at once. Raises KeyError."""

    def finish_staging(self) -> None:
        """As if the time had passed."""

    def stop_staging(self) -> None:
        """Where it is; it leaves its pose, too."""

    @property
    def staging_seconds_left(self) -> float:
        """
        Until it is there and has turned or sat down. 0: it isn't going anywhere.
        """

    @property
    def staging_pose(self) -> str | None:
        """The pose that it has or is taking, or None."""

class LayerBlend(enum.Enum):
    """How a clip goes over what is below."""

    REPLACE = 0
    """Instead of it, as much as the weight says."""

    ADDITIVE = 1
    """On top: what it changes from its first frame."""

    ADDITIVE_FROM_REST = 2
    """On top: what it changes from the rest pose of the skeleton."""

class VisemeTrack:
    """What a mouth does during a voice; see ModelInstance.speak."""

    @staticmethod
    def load(path: str) -> VisemeTrack:
        """
        Made with `mge lipsync voice.ogg`, Rhubarb or Amazon Polly. Relative to the asset root, also in packs. Raises EngineError.
        """

    @staticmethod
    def parse(text: str) -> VisemeTrack:
        """The same from its text."""

    @staticmethod
    def from_text(text: str, seconds: float = 0.0, language: str = 'en') -> VisemeTrack:
        """
        Guessed from what is said, in English ('en') or Spanish ('es'). seconds 0: as long as it takes to say it.
        """

    @property
    def duration(self) -> float: ...

    @property
    def keys(self) -> list[tuple[float, str, float]]:
        """(seconds, viseme, weight) of each."""

class AttentionSettings:
    """
    See ModelInstance.attention_settings. Angles in degrees: to the sides, and up or down.
    """

    @property
    def eyes(self) -> Vec3:
        """From the origin of the character; where others look at, too."""

    @eyes.setter
    def eyes(self, arg: Vec3, /) -> None: ...

    @property
    def reach(self) -> Vec2:
        """Beyond, it doesn't look."""

    @reach.setter
    def reach(self, arg: Vec2, /) -> None: ...

    @property
    def eyes_limit(self) -> Vec2: ...

    @eyes_limit.setter
    def eyes_limit(self, arg: Vec2, /) -> None: ...

    @property
    def head_seconds(self) -> float:
        """To get there, more or less."""

    @head_seconds.setter
    def head_seconds(self, arg: float, /) -> None: ...

    @property
    def eyes_seconds(self) -> float: ...

    @eyes_seconds.setter
    def eyes_seconds(self, arg: float, /) -> None: ...

    @property
    def strength(self) -> float:
        """Of all of it: 0 to 1."""

    @strength.setter
    def strength(self, arg: float, /) -> None: ...

class SpringChain:
    """How hair or cloth moves; see ModelInstance.add_spring."""

    def __init__(self) -> None: ...

    @property
    def stiffness(self) -> float:
        """Swings per second: less is softer, and comes later."""

    @stiffness.setter
    def stiffness(self, arg: float, /) -> None: ...

    @property
    def damping(self) -> float:
        """0: it goes on swinging; 1: it goes back without that."""

    @damping.setter
    def damping(self, arg: float, /) -> None: ...

    @property
    def gravity(self) -> float:
        """Of 9.81. The pose in the file of the model is how it hangs."""

    @gravity.setter
    def gravity(self, arg: float, /) -> None: ...

    @property
    def air(self) -> float:
        """
        How much it is held back when the character runs, and moved by the wind.
        """

    @air.setter
    def air(self, arg: float, /) -> None: ...

    @property
    def radius(self) -> float:
        """Against the colliders, in units of the model."""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def max_degrees(self) -> float:
        """Of each joint, from where the animation has it."""

    @max_degrees.setter
    def max_degrees(self, arg: float, /) -> None: ...

class StageSet:
    """The marks of a scene, and its floor; see ModelInstance.walk_to_mark."""

    def __init__(self) -> None: ...

    def set_mark(self, name: str, position: Vec3, yaw: float = 0.0, pose: str = '') -> None:
        """
        Adds it, or changes the one with that name. yaw: to where one looks from there, in degrees: 0 along +Z, 90 along +X. pose: what one does there, of set_staging_pose.
        """

    def set_floor(self, floor: NavMesh | None) -> None:
        """
        Where one can walk, which it copies. None: everywhere, in straight lines.
        """

class Model:
    """
    A glTF model. Without a GPU it has its nodes, skins and clips but draws nothing.
    """

    @staticmethod
    def load(path: str, app: Application | None = None) -> Model:
        """
        .gltf or .glb, relative to the asset root (packs first). Raises EngineError.
        """

    @staticmethod
    def load_memory(data: bytes, app: Application | None = None) -> Model: ...

    @property
    def is_alive(self) -> bool: ...

    @property
    def node_count(self) -> int: ...

    @property
    def mesh_count(self) -> int: ...

    @property
    def clip_count(self) -> int: ...

    @property
    def clip_names(self) -> list[str]:
        """The file's animations, in file order."""

    def clip_duration(self, clip: int | str) -> float:
        """Seconds of a clip (index or name)."""

    def find_clip(self, name: str) -> int:
        """Index of a clip, -1 if unknown."""

    def instantiate(self) -> ModelInstance:
        """Adds the model's entities to the app's world."""

    def destroy(self) -> None:
        """Releases it and destroys its instances."""

class AnimatorParameter(enum.Enum):
    FLOAT = 0

    BOOL = 1

    TRIGGER = 2
    """Reset by the transition that uses it."""

class AnimatorCondition(enum.Enum):
    GREATER = 0

    LESS = 1

    IS_TRUE = 2

    IS_FALSE = 3

class AnimatorController:
    """A state machine of clips, built once and attached to model instances."""

    def __init__(self) -> None: ...

    def add_parameter(self, name: str, type: AnimatorParameter = AnimatorParameter.FLOAT) -> None: ...

    def add_state(self, name: str, clip: int, duration: float, speed: float = 1.0, loop: bool = True) -> int:
        """
        Returns the state's index (the first is the default). duration: Model.clip_duration(clip).
        """

    def add_event(self, state: int, time: float, name: str) -> None:
        """
        A named event `time` seconds into the state, reported once per crossing.
        """

    def set_default_state(self, state: int) -> None: ...

    def add_transition(self, from_state: int, to_state: int, duration: float = 0.10000000149011612, exit_time: float = -1.0) -> int:
        """
        from_state -1 = any state; duration = crossfade seconds; exit_time = normalized time to wait for (below 0: none). Returns the transition's index.
        """

    def add_condition(self, transition: int, parameter: str, op: AnimatorCondition = AnimatorCondition.IS_TRUE, threshold: float = 0.0) -> None:
        """Every condition of a transition must hold."""

class ParticlePreset(enum.Enum):
    SPARKS = 0

    FIRE = 1

    SMOKE = 2

    EXPLOSION = 3

    RAIN = 4

class EmitterShape(enum.Enum):
    POINT = 0

    SPHERE = 1

    CONE = 2

    BOX = 3

class ParticleEmitterDesc:
    """What an emitter spawns. Ranges are random per particle."""

    def __init__(self) -> None: ...

    @staticmethod
    def preset(preset: ParticlePreset) -> ParticleEmitterDesc:
        """The settings of a preset, to adjust."""

    @property
    def capacity(self) -> int:
        """Pool size: new particles are dropped when it is full."""

    @capacity.setter
    def capacity(self, arg: int, /) -> None: ...

    @property
    def rate(self) -> float:
        """Particles per second."""

    @rate.setter
    def rate(self, arg: float, /) -> None: ...

    @property
    def burst_count(self) -> int:
        """Emitted at once, every burst_interval."""

    @burst_count.setter
    def burst_count(self, arg: int, /) -> None: ...

    @property
    def burst_interval(self) -> float:
        """Seconds; 0 = only once, at the start."""

    @burst_interval.setter
    def burst_interval(self, arg: float, /) -> None: ...

    @property
    def duration(self) -> float:
        """Seconds of emission; 0 = forever."""

    @duration.setter
    def duration(self, arg: float, /) -> None: ...

    @property
    def loop(self) -> bool:
        """Restart after duration."""

    @loop.setter
    def loop(self, arg: bool, /) -> None: ...

    @property
    def shape(self) -> EmitterShape: ...

    @shape.setter
    def shape(self, arg: EmitterShape, /) -> None: ...

    @property
    def direction(self) -> Vec3: ...

    @direction.setter
    def direction(self, arg: Vec3, /) -> None: ...

    @property
    def cone_angle(self) -> float:
        """Degrees."""

    @cone_angle.setter
    def cone_angle(self, arg: float, /) -> None: ...

    @property
    def radius(self) -> float: ...

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def box_half_extents(self) -> Vec3: ...

    @box_half_extents.setter
    def box_half_extents(self, arg: Vec3, /) -> None: ...

    @property
    def world_space(self) -> bool:
        """Particles stay where they were emitted when the emitter moves."""

    @world_space.setter
    def world_space(self, arg: bool, /) -> None: ...

    @property
    def life_min(self) -> float: ...

    @life_min.setter
    def life_min(self, arg: float, /) -> None: ...

    @property
    def life_max(self) -> float: ...

    @life_max.setter
    def life_max(self, arg: float, /) -> None: ...

    @property
    def speed_min(self) -> float: ...

    @speed_min.setter
    def speed_min(self, arg: float, /) -> None: ...

    @property
    def speed_max(self) -> float: ...

    @speed_max.setter
    def speed_max(self, arg: float, /) -> None: ...

    @property
    def size_min(self) -> float: ...

    @size_min.setter
    def size_min(self, arg: float, /) -> None: ...

    @property
    def size_max(self) -> float: ...

    @size_max.setter
    def size_max(self, arg: float, /) -> None: ...

    @property
    def gravity(self) -> Vec3: ...

    @gravity.setter
    def gravity(self, arg: Vec3, /) -> None: ...

    @property
    def drag(self) -> float:
        """Fraction of the velocity lost per second."""

    @drag.setter
    def drag(self, arg: float, /) -> None: ...

    @property
    def color_over_life(self) -> list[tuple[float, Vec4]]:
        """1 to 4 (life fraction, Vec4) keys."""

    @color_over_life.setter
    def color_over_life(self, arg: _Sequence[tuple[float, Vec4]], /) -> None: ...

    @property
    def size_over_life(self) -> list[tuple[float, float]]:
        """1 to 4 (life fraction, size multiplier) keys."""

    @size_over_life.setter
    def size_over_life(self, arg: _Sequence[tuple[float, float]], /) -> None: ...

    @property
    def additive(self) -> bool:
        """Additive blending (fire, sparks) instead of alpha."""

    @additive.setter
    def additive(self, arg: bool, /) -> None: ...

    @property
    def seed(self) -> int:
        """Same seed and steps = same particles."""

    @seed.setter
    def seed(self, arg: int, /) -> None: ...

class ParticleCollision:
    """
    What particles on the GPU do where they meet what the camera sees. What it doesn't see, or what isn't opaque, isn't there.
    """

    def __init__(self) -> None: ...

    @property
    def enabled(self) -> bool: ...

    @enabled.setter
    def enabled(self, arg: bool, /) -> None: ...

    @property
    def bounce(self) -> float:
        """How much of the speed towards the surface comes back."""

    @bounce.setter
    def bounce(self, arg: float, /) -> None: ...

    @property
    def friction(self) -> float:
        """How much of the speed along it is lost."""

    @friction.setter
    def friction(self, arg: float, /) -> None: ...

    @property
    def thickness(self) -> float:
        """
        World units: a surface that moves takes along the particles that far behind it.
        """

    @thickness.setter
    def thickness(self, arg: float, /) -> None: ...

    @property
    def dies(self) -> bool:
        """Ends there, like a drop of rain."""

    @dies.setter
    def dies(self, arg: bool, /) -> None: ...

class ParticleEmitter:
    """
    Particles stepped after on_update and drawn in the 3D pass while this object lives (keep a reference). Without an app, call update(dt). gpu=True: on the GPU, for tens or hundreds of thousands (without one, on the CPU as usual).
    """

    @overload
    def __init__(self, desc: ParticleEmitterDesc, app: Application | None = None, *, gpu: bool = False) -> None: ...

    @overload
    def __init__(self, preset: ParticlePreset, app: Application | None = None, *, gpu: bool = False) -> None: ...

    @property
    def position(self) -> Vec3:
        """Where it emits; setting it detaches it from its entity."""

    @position.setter
    def position(self, arg: Vec3, /) -> None: ...

    def attach(self, entity: Entity | None) -> None:
        """
        Emits from an entity's Transform (position and rotation); None goes back to `position`.
        """

    @property
    def attached(self) -> Entity | None: ...

    def burst(self, count: int) -> None:
        """Emits `count` particles now."""

    def play(self) -> None:
        """Starts or restarts emitting."""

    def stop(self) -> None:
        """Stops emitting; living particles finish."""

    def clear(self) -> None:
        """Removes every particle."""

    def update(self, dt: float) -> None: ...

    @property
    def alive_count(self) -> int:
        """Living particles; on the GPU, at most."""

    @property
    def on_gpu(self) -> bool: ...

    @property
    def collision(self) -> ParticleCollision:
        """With the scene, for emitters on the GPU."""

    @collision.setter
    def collision(self, arg: ParticleCollision, /) -> None: ...

    @property
    def emitting(self) -> bool: ...

    @property
    def finished(self) -> bool:
        """Emission over and every particle dead."""

class Anchor(enum.Enum):
    TOP_LEFT = 0

    TOP = 1

    TOP_RIGHT = 2

    LEFT = 3

    CENTER = 4

    RIGHT = 5

    BOTTOM_LEFT = 6

    BOTTOM = 7

    BOTTOM_RIGHT = 8

class UiScope:
    """Returned by ui.frame/panel/row/column: use it with `with`."""

    def __enter__(self) -> None: ...

    def __exit__(self, type: object | None, value: object | None, traceback: object | None) -> None: ...

class Ui:
    """
    Menus and HUDs, rebuilt every frame in on_render. Coordinates are logical pixels, y down. Widget ids are their labels: "Play##menu" shows "Play". Arrows / D-pad move the focus, Enter / Space / South confirm.
    """

    def begin(self, width: float = 0.0, height: float = 0.0) -> None:
        """
        Starts the frame's UI. The size defaults to the window's (required headless).
        """

    def end(self) -> None:
        """Ends and draws it."""

    def begin_panel(self, id: str, width: float = 0.0, height: float = 0.0, anchor: Anchor = Anchor.TOP_LEFT, x: float = 0.0, y: float = 0.0) -> None:
        """
        A panel with a background at an anchor of the screen, moved by (x, y); its children stack vertically. A 0 width or height fits the content.
        """

    def end_panel(self) -> None: ...

    def begin_row(self) -> None: ...

    def begin_column(self) -> None: ...

    def end_layout(self) -> None:
        """Ends a row or column."""

    def frame(self, width: float = 0.0, height: float = 0.0) -> UiScope:
        """`with ui.frame():` = begin() … end()."""

    def panel(self, id: str, width: float = 0.0, height: float = 0.0, anchor: Anchor = Anchor.TOP_LEFT, x: float = 0.0, y: float = 0.0) -> UiScope:
        """`with ui.panel(...):` = begin_panel(...) … end_panel()."""

    def row(self) -> UiScope:
        """`with ui.row():` lays its children out side by side."""

    def column(self) -> UiScope: ...

    def spacer(self, pixels: float) -> None: ...

    def label(self, text: str) -> None: ...

    def button(self, label: str) -> bool:
        """True on the frame it is clicked or confirmed."""

    def toggle(self, label: str, value: bool) -> bool:
        """Returns the new value."""

    def slider(self, label: str, value: float, min: float = 0.0, max: float = 1.0, step: float = 0.0) -> float:
        """
        Returns the new value. Left/right change it by step (default: 1/20 of the range).
        """

    def text_field(self, label: str, text: str, max_length: int = 64) -> str:
        """Single-line text input. Returns the new text."""

    def progress_bar(self, fraction: float, overlay: str = '') -> None: ...

    @property
    def scale(self) -> float:
        """Size of text, padding and widgets (1 by default)."""

    @scale.setter
    def scale(self, arg: float, /) -> None: ...

    @property
    def text_scale(self) -> float:
        """Of the texts alone, on top of scale; widgets grow with them."""

    @text_scale.setter
    def text_scale(self, arg: float, /) -> None: ...

    def set_font(self, font: Font | None, size: float = 16.0) -> None:
        """Of all widgets and subtitles, size in pixels; None: the built-in one."""

    @property
    def text_effects(self) -> TextEffects:
        """Outline and shadow of all its texts, times the scale."""

    @text_effects.setter
    def text_effects(self, arg: TextEffects, /) -> None: ...

    def set_high_contrast(self, on: bool) -> None:
        """White, black and yellow with outlines, or the normal colours again."""

    @property
    def back_pressed(self) -> bool:
        """Escape or gamepad East: close the menu."""

    def touch_stick(self, id: str, x: float, y: float, width: float, height: float, radius: float = 60.0) -> tuple[float, float]:
        """
        A stick for the thumb that lands in this area, without layout: (x, y) from -1 to 1 like that of a gamepad, y pointing down.
        """

    def action_glyph(self, action: str, height: float = 0.0) -> None:
        """
        A picture of the control of an action: a key, or a button as it is on the gamepad that is in use. height 0: that of the text around it.
        """

    def draw_action_glyph(self, action: str, x: float, y: float, height: float, alpha: float = 1.0) -> None:
        """The same around a point, without layout."""

    def touch_button(self, label: str, x: float, y: float, width: float, height: float) -> TouchButton:
        """
        A round button, without layout. Several can be held at once, with a stick.
        """

    def wants_touch(self, touch: Touch) -> bool:
        """This finger landed on a control or a panel: the game should ignore it."""

    @property
    def wants_mouse(self) -> bool:
        """The mouse is over a panel: the game should ignore the click."""

    @property
    def wants_text_input(self) -> bool:
        """A text field has the focus: the game should ignore letter keys."""

    @property
    def command_count(self) -> int:
        """Draw commands of the last frame (for tests)."""

class NetChannel(enum.Enum):
    UNRELIABLE = 0
    """May be lost or arrive out of order (state)."""

    RELIABLE = 1
    """Delivered once, in order (events, chat)."""

class NetEventType(enum.Enum):
    CONNECTED = 0

    DISCONNECTED = 1

    MESSAGE = 2

class DisconnectReason(enum.Enum):
    NONE = 0

    REQUESTED = 1

    TIMED_OUT = 2

    REJECTED = 3

    SERVER_FULL = 4

    KICKED = 5

class NetClientState(enum.Enum):
    DISCONNECTED = 0

    CONNECTING = 1

    CONNECTED = 2

class NetEvent:
    @property
    def type(self) -> NetEventType: ...

    @property
    def client(self) -> int | None: ...

    @property
    def reason(self) -> DisconnectReason:
        """Of a disconnect."""

    @property
    def channel(self) -> NetChannel: ...

    @property
    def data(self) -> bytes: ...

class NetTransport:
    """Sends and receives datagrams."""

    @staticmethod
    def udp(port: int = 0) -> NetTransport:
        """A UDP socket on all interfaces (0 = any free port)."""

    @property
    def port(self) -> int: ...

class NetSimulator:
    """
    A deterministic network inside the process, on a clock you advance: for tests with latency and loss.
    """

    def __init__(self, seed: int = 1) -> None: ...

    def endpoint(self, port: int) -> NetTransport:
        """A transport at 127.0.0.1:port."""

    def set_conditions(self, latency_ms: float = 0.0, jitter_ms: float = 0.0, loss: float = 0.0, duplicate: float = 0.0) -> None:
        """One-way latency; loss and duplicate from 0 to 1."""

    def advance(self, seconds: float) -> None: ...

    @property
    def now(self) -> float:
        """Seconds."""

class NetServer:
    """Accepts clients on a transport. Call update() every tick."""

    def __init__(self, transport: NetTransport, protocol_id: int = 1296516401, timeout: float = 5.0, max_clients: int = 16) -> None:
        """
        protocol_id must be the same on both sides; timeout: seconds of silence before a disconnect.
        """

    def update(self, now: float) -> None:
        """Seconds, from any clock that only goes forward."""

    def events(self) -> list[NetEvent]:
        """The NetEvents since the last call."""

    def send(self, client: int, data: object, channel: NetChannel = NetChannel.RELIABLE) -> bool:
        """
        False: unknown client, more than 1024 bytes, or too many unacknowledged messages.
        """

    def broadcast(self, data: object, channel: NetChannel = NetChannel.RELIABLE) -> None: ...

    def kick(self, client: int) -> None: ...

    @property
    def clients(self) -> list[int]: ...

    @property
    def client_count(self) -> int: ...

class NetClient:
    """Connects to one NetServer. Call update() every tick."""

    def __init__(self, transport: NetTransport, protocol_id: int = 1296516401, timeout: float = 5.0) -> None: ...

    def connect(self, address: str, now: float) -> None:
        """address: "127.0.0.1:7777"."""

    def disconnect(self) -> None: ...

    def update(self, now: float) -> None: ...

    def events(self) -> list[NetEvent]:
        """The NetEvents since the last call."""

    def send(self, data: object, channel: NetChannel = NetChannel.RELIABLE) -> bool: ...

    @property
    def state(self) -> NetClientState: ...

    @property
    def id(self) -> int | None:
        """The server's id for this client, or None."""

    @property
    def rtt_ms(self) -> float:
        """Smoothed round trip."""

class ReplicationServer:
    """Sends the replicated entities of a world to every client."""

    def __init__(self, world: World, server: NetServer, components: _Sequence[str] | None = None) -> None:
        """
        components: names of the replicated components (default: Transform), the same on both sides. Python classes need World.register_component.
        """

    def replicate(self, entity: Entity, owner: int | None = None) -> None:
        """owner: the client whose inputs control it (None = the server's)."""

    def set_input(self, fn: object | None) -> None:
        """
        fn(entity, input: bytes, dt) applies one input to its entity. The same function runs on the server and on the client that owns the entity (prediction).
        """

    def update(self, now: float, dt: float) -> None:
        """
        Every fixed step: updates the session too (its events() has the connects), applies the inputs and sends snapshots.
        """

class ReplicationClient:
    """Mirrors the server's replicated entities in a world."""

    def __init__(self, world: World, client: NetClient, components: _Sequence[str] | None = None) -> None:
        """
        components: names of the replicated components (default: Transform), the same on both sides. Python classes need World.register_component.
        """

    def set_input(self, fn: object | None) -> None:
        """
        fn(entity, input: bytes, dt) applies one input to its entity. The same function runs on the server and on the client that owns the entity (prediction).
        """

    def update(self, now: float, dt: float, input: object = ...) -> None:
        """
        Every fixed step: sends this step's input, predicts the owned entity and applies snapshots. Updates the session too.
        """

    def interpolate(self, now: float) -> None:
        """Before drawing: places the remote entities between two snapshots."""

    @property
    def owned_entity(self) -> Entity | None:
        """The entity this client controls, or None."""

    @property
    def entity_count(self) -> int: ...

def jolt_available() -> bool:
    """
    Whether this build has Jolt physics (-DMGE_WITH_JOLT=ON). Without it JoltWorld() raises.
    """

class JoltShape(enum.Enum):
    BOX = 0

    SPHERE = 1

    CAPSULE = 2
    """Along local y: radius + half_height of the cylinder part."""

    CYLINDER = 3
    """Along local y."""

class JoltMotion(enum.Enum):
    STATIC = 0

    KINEMATIC = 1

    DYNAMIC = 2

class JoltJointType(enum.Enum):
    FIXED = 0

    HINGE = 1
    """Around axis through anchor; limits in radians."""

    SLIDER = 2
    """Along axis; limits in metres."""

    BALL = 3

    DISTANCE = 4
    """
    Between anchor (on a) and anchor_b (on b); limits in metres, by default the distance now.
    """

class JoltBodyDesc:
    def __init__(self, shape: JoltShape = JoltShape.BOX, motion: JoltMotion = JoltMotion.DYNAMIC, half_extents: Vec3 = ..., radius: float = 0.5, half_height: float = 0.5, mass: float = 0.0, friction: float = 0.5, restitution: float = 0.0, linear_damping: float = 0.05000000074505806, angular_damping: float = 0.05000000074505806, gravity_factor: float = 1.0, sensor: bool = False, continuous: bool = False, user_data: int = 0, collision_group: int = 0) -> None:
        """By default, a dynamic 1 m box."""

    @property
    def shape(self) -> JoltShape: ...

    @shape.setter
    def shape(self, arg: JoltShape, /) -> None: ...

    @property
    def motion(self) -> JoltMotion: ...

    @motion.setter
    def motion(self, arg: JoltMotion, /) -> None: ...

    @property
    def half_extents(self) -> Vec3:
        """Box."""

    @half_extents.setter
    def half_extents(self, arg: Vec3, /) -> None: ...

    @property
    def radius(self) -> float:
        """Sphere, capsule, cylinder."""

    @radius.setter
    def radius(self, arg: float, /) -> None: ...

    @property
    def half_height(self) -> float:
        """Capsule, cylinder."""

    @half_height.setter
    def half_height(self, arg: float, /) -> None: ...

    @property
    def mass(self) -> float:
        """kg; 0 = from the volume at 1000 kg/m^3."""

    @mass.setter
    def mass(self, arg: float, /) -> None: ...

    @property
    def friction(self) -> float: ...

    @friction.setter
    def friction(self, arg: float, /) -> None: ...

    @property
    def restitution(self) -> float: ...

    @restitution.setter
    def restitution(self, arg: float, /) -> None: ...

    @property
    def linear_damping(self) -> float: ...

    @linear_damping.setter
    def linear_damping(self, arg: float, /) -> None: ...

    @property
    def angular_damping(self) -> float: ...

    @angular_damping.setter
    def angular_damping(self, arg: float, /) -> None: ...

    @property
    def gravity_factor(self) -> float: ...

    @gravity_factor.setter
    def gravity_factor(self, arg: float, /) -> None: ...

    @property
    def sensor(self) -> bool:
        """Doesn't collide."""

    @sensor.setter
    def sensor(self, arg: bool, /) -> None: ...

    @property
    def continuous(self) -> bool:
        """Against tunnelling (fast projectiles)."""

    @continuous.setter
    def continuous(self, arg: bool, /) -> None: ...

    @property
    def user_data(self) -> int: ...

    @user_data.setter
    def user_data(self, arg: int, /) -> None: ...

    @property
    def collision_group(self) -> int:
        """Bodies sharing a non-zero group never collide."""

    @collision_group.setter
    def collision_group(self, arg: int, /) -> None: ...

class JoltJointDesc:
    def __init__(self, type: JoltJointType = JoltJointType.FIXED, anchor: Vec3 = ..., axis: Vec3 = ..., anchor_b: Vec3 = ..., min_limit: float | None = None, max_limit: float | None = None, motor: bool = False, motor_speed: float = 0.0, max_motor_force: float = 10000.0, break_force: float = 0.0) -> None:
        """Anchors and axes are in world space."""

    @property
    def type(self) -> JoltJointType: ...

    @type.setter
    def type(self, arg: JoltJointType, /) -> None: ...

    @property
    def anchor(self) -> Vec3: ...

    @anchor.setter
    def anchor(self, arg: Vec3, /) -> None: ...

    @property
    def axis(self) -> Vec3: ...

    @axis.setter
    def axis(self, arg: Vec3, /) -> None: ...

    @property
    def anchor_b(self) -> Vec3: ...

    @anchor_b.setter
    def anchor_b(self, arg: Vec3, /) -> None: ...

    @property
    def min_limit(self) -> float | None:
        """None = no limit."""

    @min_limit.setter
    def min_limit(self, arg: float | None, /) -> None: ...

    @property
    def max_limit(self) -> float | None:
        """None = no limit."""

    @max_limit.setter
    def max_limit(self, arg: float | None, /) -> None: ...

    @property
    def motor(self) -> bool: ...

    @motor.setter
    def motor(self, arg: bool, /) -> None: ...

    @property
    def motor_speed(self) -> float:
        """rad/s or m/s."""

    @motor_speed.setter
    def motor_speed(self, arg: float, /) -> None: ...

    @property
    def max_motor_force(self) -> float:
        """N·m or N."""

    @max_motor_force.setter
    def max_motor_force(self, arg: float, /) -> None: ...

    @property
    def break_force(self) -> float:
        """N; 0 = unbreakable."""

    @break_force.setter
    def break_force(self, arg: float, /) -> None: ...

class JoltRayHit:
    @property
    def body(self) -> int: ...

    @property
    def distance(self) -> float: ...

    @property
    def point(self) -> Vec3: ...

    @property
    def normal(self) -> Vec3: ...

class JoltWorld:
    """
    Rigid bodies that rotate and joints, on Jolt Physics. Deterministic. Bodies and joints are ints; an unknown one raises KeyError.
    """

    def __init__(self, gravity: Vec3 = ...) -> None: ...

    def step(self, dt: float) -> None: ...

    @property
    def body_count(self) -> int: ...

    def add_body(self, desc: JoltBodyDesc, position: Vec3, rotation: Quat = ...) -> int: ...

    def remove_body(self, body: int) -> None: ...

    def transform(self, body: int) -> tuple[Vec3, Quat]:
        """(position, rotation)"""

    def set_transform(self, body: int, position: Vec3 | None = None, rotation: Quat | None = None) -> None:
        """Teleports it; None keeps the current value."""

    def velocity(self, body: int) -> Vec3: ...

    def set_velocity(self, body: int, velocity: Vec3) -> None: ...

    def add_impulse(self, body: int, impulse: Vec3) -> None: ...

    def add_force(self, body: int, force: Vec3) -> None:
        """Until the next step."""

    def add_joint(self, a: int, b: int | None, desc: JoltJointDesc) -> int:
        """b=None attaches a to the world."""

    def remove_joint(self, joint: int) -> None: ...

    def joint_position(self, joint: int) -> float:
        """
        Hinge angle (radians) or slider position (metres) since creation; 0 for other joints.
        """

    def joint_is_broken(self, joint: int) -> bool: ...

    def raycast(self, origin: Vec3, direction: Vec3, max_distance: float = 1000.0) -> JoltRayHit | None: ...

    def set_body(self, world: World, entity: Entity, desc: JoltBodyDesc) -> None:
        """
        Gives an entity a body, created at its Transform by the next step_world().
        """

    def body_of(self, world: World, entity: Entity) -> int | None:
        """The body of an entity, or None before the first step_world()."""

    def step_world(self, world: World, dt: float) -> None:
        """
        step() for entities: creates and removes their bodies, moves the kinematic ones to their Transform and writes the dynamic ones back to it. Call it in on_fixed_update.
        """

class ModuleFlags(enum.Enum):
    NONE = 0

    PLATFORM = 1

    GPU = 2

    GRAPHICS = 4

    AUDIO = 8

    DEFAULT = 15

NONE: ModuleFlags = ModuleFlags.NONE

PLATFORM: ModuleFlags = ModuleFlags.PLATFORM

GPU: ModuleFlags = ModuleFlags.GPU

GRAPHICS: ModuleFlags = ModuleFlags.GRAPHICS

AUDIO: ModuleFlags = ModuleFlags.AUDIO

DEFAULT: ModuleFlags = ModuleFlags.DEFAULT

class Key(enum.Enum):
    UNKNOWN = 0

    W = 23

    A = 1

    S = 19

    D = 4

    E = 5

    Q = 17

    R = 18

    F = 6

    SPACE = 37

    ESCAPE = 39

    ENTER = 38

    TAB = 40

    LEFT_SHIFT = 42

    LEFT_CTRL = 44

    UP = 48

    DOWN = 49

    LEFT = 50

    RIGHT = 51

    B = 2

    C = 3

    G = 7

    H = 8

    I = 9

    J = 10

    K = 11

    L = 12

    M = 13

    N = 14

    O = 15

    P = 16

    T = 20

    U = 21

    V = 22

    X = 24

    Y = 25

    Z = 26

    NUM0 = 27

    NUM1 = 28

    NUM2 = 29

    NUM3 = 30

    NUM4 = 31

    NUM5 = 32

    NUM6 = 33

    NUM7 = 34

    NUM8 = 35

    NUM9 = 36

    BACKSPACE = 41

    RIGHT_SHIFT = 43

    RIGHT_CTRL = 45

    LEFT_ALT = 46

    RIGHT_ALT = 47

    F1 = 52

    F2 = 53

    F3 = 54

    F4 = 55

    F5 = 56

    F6 = 57

    F7 = 58

    F8 = 59

    F9 = 60

    F10 = 61

    F11 = 62

    F12 = 63

UNKNOWN: Key = Key.UNKNOWN

W: Key = Key.W

A: Key = Key.A

S: Key = Key.S

D: Key = Key.D

E: Key = Key.E

Q: Key = Key.Q

R: Key = Key.R

F: Key = Key.F

SPACE: Key = Key.SPACE

ESCAPE: Key = Key.ESCAPE

ENTER: Key = Key.ENTER

TAB: Key = Key.TAB

LEFT_SHIFT: Key = Key.LEFT_SHIFT

LEFT_CTRL: Key = Key.LEFT_CTRL

UP: Key = Key.UP

DOWN: Key = Key.DOWN

LEFT: MouseButton = MouseButton.LEFT

RIGHT: MouseButton = MouseButton.RIGHT

class MouseButton(enum.Enum):
    LEFT = 0

    RIGHT = 2

    MIDDLE = 1

    X1 = 3

    X2 = 4

MIDDLE: MouseButton = MouseButton.MIDDLE

class Time:
    @property
    def delta(self) -> float: ...

    @property
    def fixed_delta(self) -> float: ...

    @property
    def alpha(self) -> float: ...

    @property
    def elapsed(self) -> float: ...

    @property
    def frame_count(self) -> int: ...

    @property
    def fps(self) -> float: ...

    @property
    def time_scale(self) -> float: ...

    @time_scale.setter
    def time_scale(self, arg: float, /) -> None: ...

class Input:
    def bind_action(self, action: str, key_name: Key | MouseButton | str) -> None: ...

    def bind_axis(self, axis: str, neg_key: Key | MouseButton | str, pos_key: Key | MouseButton | str) -> None: ...

    def is_action_down(self, action: str) -> bool: ...

    def action_label(self, action: str) -> str:
        """
        The control of an action to put in a sentence, on the device that was used last: "E", "Space", "A", or "Cross" with a gamepad of PlayStation. ui.action_glyph() is the picture of it.
        """

    def action_down(self, action: str) -> bool: ...

    def is_action_pressed(self, action: str) -> bool: ...

    def action_pressed(self, action: str) -> bool: ...

    def is_action_released(self, action: str) -> bool: ...

    def action_released(self, action: str) -> bool: ...

    def get_axis(self, axis: str) -> float: ...

    def key_down(self, key: Key | MouseButton | str) -> bool:
        """
        A Key, a MouseButton or a name: "A", "7", "F5", "Left", "LeftShift", "MouseLeft"… (any case). An unknown name raises ValueError, here and in the bindings.
        """

    def key_pressed(self, key: Key | MouseButton | str) -> bool:
        """Went down this frame."""

    def key_released(self, key: Key | MouseButton | str) -> bool:
        """Went up this frame."""

    @property
    def mouse_pos(self) -> Vec2: ...

    @property
    def mouse_delta(self) -> Vec2: ...

    def mouse_down(self, button: MouseButton | int = 0) -> bool:
        """A MouseButton, or 0 (left), 1 (middle), 2 (right)."""

    def mouse_pressed(self, button: MouseButton | int = 0) -> bool: ...

    def mouse_released(self, button: MouseButton | int = 0) -> bool: ...

    def set_relative_mouse(self, locked: bool) -> None: ...

    def is_relative_mouse(self) -> bool: ...

    def inject_key(self, key: Key | MouseButton | str, down: bool) -> None:
        """
        Presses or releases a key or mouse button, for tests (also headless). It reaches the UI too.
        """

    @property
    def gamepad_count(self) -> int: ...

    def gamepad_connected(self, gamepad: int = 0) -> bool: ...

    def gamepad_name(self, gamepad: int = 0) -> str: ...

    def gamepad_down(self, gamepad: int, button: str) -> bool: ...

    def gamepad_pressed(self, gamepad: int, button: str) -> bool: ...

    def gamepad_released(self, gamepad: int, button: str) -> bool: ...

    def gamepad_axis(self, gamepad: int, axis: str) -> float: ...

    def gamepad_stick(self, gamepad: int = 0, left: bool = True) -> Vec2: ...

    def rumble(self, gamepad: int, low_frequency: float, high_frequency: float, duration_ms: int) -> bool: ...

    @property
    def last_device(self) -> str: ...

    @property
    def last_gamepad(self) -> int: ...

    def bind_action_gamepad(self, action: str, gamepad: int, button: str) -> None: ...

    def bind_axis_gamepad(self, axis: str, gamepad: int, gamepad_axis: str, scale: float = 1.0) -> None: ...

    def inject_text(self, text: str) -> None:
        """Typed text for this frame, for tests of text fields."""

    def inject_gamepad(self, gamepad: int, connected: bool, name: str = '') -> None: ...

    def inject_gamepad_button(self, gamepad: int, button: str, down: bool) -> None: ...

    def inject_gamepad_axis(self, gamepad: int, axis: str, value: float) -> None: ...

    def inject_touch(self, id: int, x: float, y: float, down: bool = True) -> None:
        """
        A finger that is there from now on or that moved, or with down=False one that is lifted.
        """

    @property
    def touches(self) -> list[Touch]:
        """
        Fingers on the screen, in the order in which they began, and those lifted this frame. The first one moves the mouse, too.
        """

    def set_mouse_touch(self, on: bool) -> None:
        """
        To try a game for phones: the left button of the mouse is a finger and, with Ctrl held, there is a second one on the other side of the middle. MGE_MOUSE_TOUCH=1 does the same.
        """

    @property
    def gestures(self) -> list[Gesture]:
        """
        Taps, long presses and swipes of this frame. Fingers on the controls and panels of the UI don't count.
        """

    @property
    def touch_transform(self) -> TouchTransform:
        """
        What the fingers did this frame, to move, zoom and turn something with them.
        """

    @property
    def gesture_settings(self) -> GestureSettings: ...

class Application:
    def __init__(self, title: str = 'miniGameEngine', width: int = 1280, height: int = 720, headless: bool = False, modules: int = 15, tick_rate: int = 60, max_frames: int = 0, vsync: bool = True) -> None: ...

    def tween(self, from_: float, to: float, duration: float, on_update: object | None = None, on_complete: object | None = None, ease: Ease = Ease.LINEAR, delay: float = 0.0, plays: int = 1, yoyo: bool = False, unscaled: bool = False) -> int:
        """
        Starts a tween on the app clock and returns its id. on_update(value) runs every frame, on_complete() once after the last play (plays=-1 = forever).
        """

    def cancel_tween(self, id: int) -> bool: ...

    def tween_active(self, id: int) -> bool: ...

    @property
    def tween_count(self) -> int: ...

    def subscribe(self, type: int, callback: object) -> int:
        """
        Calls callback(type, payload: bytes) for every event of this type; returns the subscription id.
        """

    def unsubscribe(self, subscription: int) -> bool: ...

    def emit(self, type: int, payload: object | None = None) -> None:
        """Queues an event, delivered after on_update this frame."""

    def publish(self, type: int, payload: object | None = None) -> None:
        """Delivers an event to subscribers right away."""

    @property
    def abilities(self) -> AbilitySystem:
        """What abilities and effects do, and how to use them."""

    def on_ability_event(self, callback: object) -> int:
        """
        Calls callback(AbilityEvent) after on_update for each event; returns the subscription id, for unsubscribe.
        """

    @property
    def items(self) -> ItemSystem:
        """What items there are, and what to do with inventories."""

    def on_item_event(self, callback: object) -> int:
        """
        Calls callback(ItemEvent) after on_update for each event; returns the subscription id, for unsubscribe.
        """

    @property
    def quests(self) -> QuestLog:
        """The quests, and how far the player is."""

    def on_quest_event(self, callback: object) -> int:
        """
        Calls callback(QuestEvent) after on_update for each event; returns the subscription id, for unsubscribe.
        """

    @property
    def replay(self) -> Replay:
        """Records and plays the input (MGE_RECORD, MGE_REPLAY)."""

    @property
    def screen_view(self) -> ScreenView:
        """
        The camera of the renderer and the window, to find what is under the mouse.
        """

    def on_attribute_change(self, callback: object) -> int:
        """
        Calls callback(entity, attribute, before, after) after on_update for each value that changed, once however often it did; returns the subscription id, for unsubscribe.
        """

    @property
    def assets_progress(self) -> AssetProgress:
        """Asynchronous loads since the last reset_assets_progress()."""

    def reset_assets_progress(self) -> None: ...

    def finish_assets(self) -> None:
        """Blocks until every pending load is uploaded."""

    def run(self) -> int: ...

    def request_stop(self) -> None: ...

    def set_manual_clock(self, auto_step: float = 0.016666666666666666) -> None: ...

    @property
    def is_running(self) -> bool: ...

    @property
    def time(self) -> Time: ...

    @property
    def input(self) -> Input: ...

    @property
    def world(self) -> World: ...

    @property
    def audio(self) -> Audio: ...

    @property
    def renderer(self) -> Renderer: ...

    @property
    def ui(self) -> Ui:
        """The immediate-mode UI, built in on_render."""

    @property
    def subtitles(self) -> Subtitles:
        """Who says what; drawn with subtitles.draw() inside of the UI."""

    def set_color_vision(self, vision: ColorVision | None) -> None:
        """
        A filter over the whole image, also the UI, for or like somebody who is colour-blind; None turns it off. MGE_COLOR_VISION=deutan starts any game with it.
        """

    @property
    def viewport(self) -> tuple: ...
