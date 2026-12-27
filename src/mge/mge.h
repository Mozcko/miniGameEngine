#pragma once

// Engine umbrella header: #include <mge/mge.h> brings in the common API.
// The core is always included. Modules are included only if the program links them:
// each module target defines MGE_HAS_<MODULE> for whoever uses it (see the CMakeLists in
// src/mge/*). That way a headless program never needs the SDL or GPU headers.

// --- Core (always) ---
#include <mge/Version.h>
#include <mge/core/2d/DragonBones.h>
#include <mge/core/2d/Rig2D.h>
#include <mge/core/2d/SpriteSheet.h>
#include <mge/core/2d/Lighting2D.h>
#include <mge/core/2d/Tilemap.h>
#include <mge/core/Application.h>
#include <mge/core/System.h>
#include <mge/core/AssetManager.h>
#include <mge/core/AssetPack.h>
#include <mge/core/Assets.h>
#include <mge/core/Camera2D.h>
#include <mge/core/Clock.h>
#include <mge/core/CrashReport.h>
#include <mge/core/Decals.h>
#include <mge/core/ReflectionProbe.h>
#include <mge/core/Water.h>
#include <mge/core/EventBus.h>
#include <mge/core/CameraMotion.h>
#include <mge/core/ChaseCamera.h>
#include <mge/core/FlyController.h>
#include <mge/core/Input.h>
#include <mge/core/InputGlyph.h>
#include <mge/core/InputMath.h>
#include <mge/core/Jobs.h>
#include <mge/core/Json.h>
#include <mge/core/LightGrid.h>
#include <mge/core/LocalLights.h>
#include <mge/core/ShadowAtlas.h>
#include <mge/core/Localization.h>
#include <mge/core/Log.h>
#include <mge/core/Module.h>
#include <mge/core/Particles.h>
#include <mge/core/Inspect.h>
#include <mge/core/Profiler.h>
#include <mge/core/Random.h>
#include <mge/core/Replay.h>
#include <mge/core/ColorVision.h>
#include <mge/core/Sequence.h>
#include <mge/core/SpscQueue.h>
#include <mge/core/TaskGraph.h>
#include <mge/core/ThirdPersonCamera.h>
#include <mge/core/Time.h>
#include <mge/core/Timer.h>
#include <mge/core/Touch.h>
#include <mge/core/Tween.h>
#include <mge/core/View.h>
#include <mge/core/ai/BehaviorTree.h>
#include <mge/core/ai/Perception.h>
#include <mge/core/ai/StateMachine.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Attention.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/Ik.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/anim/Overlay.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/anim/RootMotion.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/dialogue/DialogueAsset.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/SystemAccess.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/math/Easing.h>
#include <mge/core/math/Geometry.h>
#include <mge/core/math/Lod.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/core/math/ShadowCascades.h>
#include <mge/core/math/Smoothing.h>
#include <mge/core/math/Spline.h>
#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridHierarchy.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/HexGrid.h>
#include <mge/core/nav/NavAgent.h>
#include <mge/core/nav/NavMesh.h>
#include <mge/core/nav/NavVolume.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/SaveFile.h>
#include <mge/core/serial/Scene.h>
#include <mge/core/serial/SceneInstance.h>
#include <mge/core/world/FloatingOrigin.h>
#include <mge/core/world/WorldPartition.h>

// --- Procedural generation (headless) ---
#ifdef MGE_HAS_PROCGEN
#include <mge/procgen/Brdf.h>
#include <mge/procgen/Font.h>
#include <mge/procgen/FontAtlas.h>
#include <mge/procgen/Image.h>
#include <mge/procgen/MeshData.h>
#include <mge/procgen/MeshOps.h>
#include <mge/procgen/Heightfield.h>
#include <mge/procgen/Noise.h>
#include <mge/procgen/SplatMap.h>
#include <mge/procgen/TerrainLod.h>
#include <mge/procgen/Primitives.h>
#include <mge/procgen/Sdf.h>
#include <mge/procgen/TextureGen.h>
#endif

// --- glTF 2.0 model import (headless, optional format loader) ---
#ifdef MGE_HAS_GLTF
#include <mge/gltf/GltfLoader.h>
#include <mge/gltf/GltfModel.h>
#endif

// --- Voxel worlds (headless) ---
#ifdef MGE_HAS_VOXEL
#include <mge/voxel/Block.h>
#include <mge/voxel/BlockEdits.h>
#include <mge/voxel/Chunk.h>
#include <mge/voxel/ChunkMesher.h>
#include <mge/voxel/ChunkStreamer.h>
#include <mge/voxel/VoxelRaycast.h>
#include <mge/voxel/VoxelWorld.h>
#endif

// --- Procedural audio (headless): mixer, synthesis ---
#ifdef MGE_HAS_SYNTH
#include <mge/synth/Delay.h>
#include <mge/synth/Reverb.h>
#include <mge/synth/Envelope.h>
#include <mge/synth/Filter.h>
#include <mge/synth/Instrument.h>
#include <mge/synth/Mixer.h>
#include <mge/synth/Music.h>
#include <mge/synth/Offline.h>
#include <mge/synth/Oscillator.h>
#include <mge/synth/Sample.h>
#include <mge/synth/Sfx.h>
#endif

// --- Physics (headless) ---
#ifdef MGE_HAS_PHYSICS
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/CollisionWorld.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/PhysicsReflection.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/Rebase.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/RootMotionSystem.h>
#include <mge/physics/SoftBody.h>
#include <mge/physics/SpatialHash.h>
#include <mge/physics/Vehicle.h>
#include <mge/physics/VoxelCollision.h>
#include <mge/physics/VoxelRaycast.h>
#endif

// --- Platform: SDL window and input ---
#ifdef MGE_HAS_PLATFORM
#include <mge/platform/Paths.h>
#include <mge/platform/PlatformModule.h>
#include <mge/platform/Window.h>
#endif

// --- GPU (SDL3 GPU: Vulkan/Metal/D3D12) ---
#ifdef MGE_HAS_GPU
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuMesh.h>
#include <mge/gpu/GpuModule.h>
#include <mge/gpu/GpuNoiseField.h>
#include <mge/gpu/Handles.h>
#include <mge/gpu/Pipeline.h>
#include <mge/gpu/Shader.h>
#include <mge/gpu/Swapchain.h>
#endif

// --- Gameplay building blocks (headless) ---
#ifdef MGE_HAS_GAMEPLAY
#include <mge/gameplay/Attributes.h>
#include <mge/gameplay/FogOfWar.h>
#include <mge/gameplay/GameplayReflection.h>
#include <mge/gameplay/GroupOrders.h>
#include <mge/gameplay/Inventory.h>
#include <mge/gameplay/ItemData.h>
#include <mge/gameplay/QuestData.h>
#include <mge/gameplay/Quests.h>
#include <mge/gameplay/Selection.h>
#endif

// --- Narrative toolkit (headless, opt-in, ADR 0014) ---
#ifdef MGE_HAS_NARRATIVE
#include <mge/narrative/AcousticStealth.h>
#include <mge/narrative/ActionPrompt.h>
#include <mge/narrative/CameraZone.h>
#include <mge/narrative/ChapterManifest.h>
#include <mge/narrative/ChoiceLog.h>
#include <mge/narrative/ClueJournal.h>
#include <mge/narrative/Cutscene.h>
#include <mge/narrative/CutscenePlayer.h>
#include <mge/narrative/DevShotDumper.h>
#include <mge/narrative/DialogueCamera.h>
#include <mge/narrative/DialogueStage.h>
#include <mge/narrative/Hotspot.h>
#include <mge/narrative/MovementLatch.h>
#include <mge/narrative/Narrative.h>
#include <mge/narrative/NarrativeTrace.h>
#include <mge/narrative/PropInspect.h>
#include <mge/narrative/QuickTime.h>
#include <mge/narrative/SceneConvention.h>
#include <mge/narrative/ShotCamera.h>
#include <mge/narrative/ShotDirector.h>
#include <mge/narrative/StorySave.h>
#endif

// --- Networking (headless): transports, connections, sessions ---
#ifdef MGE_HAS_NET
#include <mge/net/Connection.h>
#include <mge/net/Lobby.h>
#include <mge/net/NetSimulator.h>
#include <mge/net/Replication.h>
#include <mge/net/Rollback.h>
#include <mge/net/Session.h>
#include <mge/net/Transport.h>
#endif

// --- UI (headless): immediate-mode widgets ---
#ifdef MGE_HAS_UI
#include <mge/ui/DialogueBox.h>
#include <mge/ui/Subtitles.h>
#include <mge/ui/TextLayout.h>
#include <mge/ui/TouchGamepad.h>
#include <mge/ui/Ui.h>
#endif
#if defined(MGE_HAS_GAMEPLAY) && defined(MGE_HAS_UI)
#include <mge/gameplay/InventoryUi.h>
#endif

// --- Services (headless): achievements, statistics, scores and cloud files, local or of Steam ---
#ifdef MGE_HAS_SERVICES
#include <mge/services/PlatformServices.h>
#endif

// --- Video (optional, MGE_VIDEO): MPEG-1 files as textures, with sound ---
#ifdef MGE_HAS_VIDEO
#include <mge/video/VideoDecoder.h>
#include <mge/video/VideoPlayer.h>
#ifdef MGE_HAS_GRAPHICS
#include <mge/video/VideoTexture.h>
#endif
#endif

// --- Jolt (optional, MGE_WITH_JOLT): rigid-body dynamics and joints ---
#ifdef MGE_HAS_JOLT
#include <mge/jolt/JoltBody.h>
#include <mge/jolt/JoltWorld.h>
#include <mge/jolt/Ragdoll.h>
#endif

// --- Lua (optional, MGE_LUA): gameplay scripting ---
#ifdef MGE_HAS_LUA
#include <mge/lua/LuaScripting.h>
#endif

// --- Graphics: renderer on SDL3 GPU ---
#ifdef MGE_HAS_GRAPHICS
#include <mge/graphics/AssetLoaders.h>
#include <mge/graphics/Batch2D.h>
#include <mge/graphics/DayNight.h>
#include <mge/graphics/DebugDraw.h>
#include <mge/graphics/DebugOverlay.h>
#include <mge/graphics/DecalSet.h>
#include <mge/graphics/ReflectionProbes.h>
#include <mge/graphics/Water.h>
#include <mge/graphics/DynamicMesh.h>
#include <mge/graphics/Environment.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/GpuParticles.h>
#include <mge/graphics/GpuScene.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/Lighting.h>
#include <mge/graphics/InspectRenderer.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/graphics/MotionVectors.h>
#include <mge/graphics/PostProcess.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/SceneViews.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/SdfRenderer.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/graphics/Sky.h>
#include <mge/graphics/Terrain.h>
#include <mge/graphics/Texture2D.h>
#include <mge/graphics/RigDraw.h>
#include <mge/graphics/TilemapDraw.h>
#include <mge/graphics/TtfFont.h>
#include <mge/graphics/UiDraw.h>
#endif

// --- Audio ---
#ifdef MGE_HAS_AUDIO
#include <mge/audio/AudioModule.h>
#endif
