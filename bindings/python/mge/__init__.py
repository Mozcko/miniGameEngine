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
    "ParticleCollision",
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
    # Quests (#516)
    "Quest",
    "QuestEvent",
    "QuestEventKind",
    "QuestLog",
    "QuestObjective",
    "QuestState",
    # Strategy toolkit (#517)
    "FogOfWar",
    "FogPicture",
    "FogState",
    "FogViewer",
    "Formation",
    "GroupOrders",
    "NavAgent",
    "ScreenView",
    "Selectable",
    "Selection",
    "SelectMode",
    "UnitOrders",
    "formation_offsets",
    # Large grids and volumes (#518)
    "GridHierarchy",
    "NavVolume",
    # Views
    "View",
    # Decals (#524)
    "Decal",
    "DecalMaterial",
    "decal_transform",
    # Terrain (#525)
    "Terrain",
    "TerrainMove",
    "TerrainRule",
    # Water and reflections (#526)
    "ReflectionProbe",
    "ScreenReflections",
    "Water",
    # Volumetric fog (#527)
    "VolumetricFog",
    # 2D lights (#529)
    "Light2D",
    "Lighting2D",
    # Crash reports (#539)
    "user_data_path",
    "install_crash_reports",
    "remove_crash_reports",
    "set_crash_note",
    "write_crash_report",
    "find_crash_reports",
    # Replays (#537)
    "Replay",
    "ReplayMode",
    # Touch
    "Touch",
    "TouchButton",
    "TouchTransform",
    "Gesture",
    "GestureSettings",
    "GestureType",
]
