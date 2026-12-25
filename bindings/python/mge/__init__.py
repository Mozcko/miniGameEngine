"""miniGameEngine Python bindings."""

from mge._mge import *  # noqa: F403

__all__ = [
    # Lifecycle & Engine
    "Application",
    "EngineError",
    "ModuleFlags",
    "Time",
    "Input",
    "Key",
    "MouseButton",
    # Math
    "Vec2",
    "Vec3",
    "Vec4",
    "Quat",
    "Mat4",
    # ECS
    "Entity",
    "World",
    "SystemPhase",
    "Transform",
    "Camera",
    "CharacterController",
    "RigidBody",
    # Graphics & UI
    "Mesh",
    "Texture2D",
    "Lighting",
    "Renderer",
    # Audio
    "Audio",
    "Sample",
    "SfxPreset",
    "SfxParams",
    # Voxel
    "BlockDesc",
    "BlockRegistry",
    "RaycastResult",
    "VoxelWorld",
    # Localization & dialogue
    "Localization",
    "Dialogue",
    "DialogueStep",
    # Tweens, sequences & events
    "Ease",
    "ease",
    "Sequence",
    # Camera rigs
    "ThirdPersonConfig",
    "ThirdPersonCamera",
    "Camera2D",
    # Navigation
    "NavMesh",
    "NavPath",
    "NavRaycastHit",
    "FlowField",
    "find_grid_path",
    # Large worlds
    "FloatingOrigin",
    "CellStreamer",
    # Rendering setup and assets
    "PointLight",
    "SpotLight",
    "ShadowSettings",
    "PostSettings",
    "Tonemap",
    "Antialiasing",
    "AssetState",
    "AssetProgress",
    "mount_asset_pack",
    "unmount_asset_packs",
    "asset_exists",
    # Models and animation
    "Model",
    "ModelInstance",
    "AnimatorController",
    "AnimatorParameter",
    "AnimatorCondition",
    # Particles
    "ParticleEmitter",
    "ParticleEmitterDesc",
    "ParticlePreset",
    "EmitterShape",
    # UI toolkit
    "Ui",
    "UiScope",
    "Anchor",
    # Networking
    "NetServer",
    "NetClient",
    "NetClientState",
    "NetEvent",
    "NetEventType",
    "NetChannel",
    "DisconnectReason",
    "NetTransport",
    "NetSimulator",
    "ReplicationServer",
    "ReplicationClient",
    # Jolt Physics (optional module)
    "jolt_available",
    "JoltWorld",
    "JoltShape",
    "JoltMotion",
    "JoltBodyDesc",
    "JoltJointType",
    "JoltJointDesc",
    "JoltRayHit",
    # Rigid bodies
    "BodyShape",
    "CollisionMesh",
    "PhysicsWorld",
    # Joints (#509)
    "JointDesc",
    "JointType",
    # 2D rigid bodies
    "Collider2D",
    "RigidBody2D",
    "Shape2D",
    "Tile2D",
    "PhysicsWorld2D",
    "RaycastHit2D",
    "TriggerEvent2D",
    "Joint2DDesc",
    "Joint2DType",
    # Vehicles (#511)
    "Vehicle",
    "VehicleWheel",
    "VehicleDrive",
    "BodyRaycastHit",
    "ChaseCamera",
    "ChaseConfig",
    # Ropes and cloths (#512)
    "SoftBody",
    # Attributes and modifiers (#513)
    "Attribute",
    "AttributeModifier",
    "Attributes",
    "ModifierOp",
    # Abilities, effects and tags (#514)
    "Abilities",
    "AbilityCheck",
    "AbilityEvent",
    "AbilityEventKind",
    "AbilityStatus",
    "AbilitySystem",
    "ActiveEffect",
    # Items and inventories (#515)
    "Inventory",
    "InventorySlot",
    "Item",
    "ItemEvent",
    "ItemEventKind",
    "ItemSystem",
]
