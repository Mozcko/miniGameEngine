# Engine core: standard library and GLM (header-only) ONLY. Including SDL or GPU is forbidden.
add_library(mge_core STATIC
    Allocations.h Allocations.cpp
    ParallelSort.h
    ScratchVector.h
    Application.h Application.cpp
    System.h System.cpp
    Assets.h Assets.cpp
    AssetManager.h AssetManager.cpp
    AssetPack.h AssetPack.cpp
    Bits.h
    Camera2D.h Camera2D.cpp
    2d/SpriteSheet.h 2d/SpriteSheet.cpp
    anim/AnimationClip.h anim/AnimationClip.cpp
    anim/Animator.h anim/Animator.cpp
    anim/Ik.h anim/Ik.cpp
    anim/Morph.h anim/Morph.cpp
    anim/Face.h anim/Face.cpp
    anim/BodyGesture.h anim/BodyGesture.cpp anim/AnimJson.h
    anim/Attention.h anim/Attention.cpp
    anim/SpringBones.h anim/SpringBones.cpp
    anim/LipSync.h anim/LipSync.cpp
    anim/Overlay.h anim/Overlay.cpp
    anim/Staging.h anim/Staging.cpp
    anim/ScratchPose.h
    anim/AnimatorPose.h anim/AnimatorPose.cpp
    anim/RootMotion.h anim/RootMotion.cpp
    anim/Skeleton.h anim/Skeleton.cpp
    2d/Tilemap.h 2d/Tilemap.cpp
    2d/Lighting2D.h 2d/Lighting2D.cpp
    2d/Rig2D.h 2d/Rig2D.cpp
    2d/DragonBones.h 2d/DragonBones.cpp
    Json.h Json.cpp
    serial/Reflection.h serial/Reflection.cpp
    serial/Scene.h serial/Scene.cpp
    serial/SceneInstance.h serial/SceneInstance.cpp
    serial/SaveFile.h serial/SaveFile.cpp
    Input.h Input.cpp
    Touch.h Touch.cpp
    InputGlyph.h InputGlyph.cpp
    InputMath.h
    Jobs.h Jobs.cpp
    TaskGraph.h TaskGraph.cpp
    Particles.h Particles.cpp
    LocalLights.h LocalLights.cpp
    LightGrid.h LightGrid.cpp
    Decals.h Decals.cpp
    ReflectionProbe.h ReflectionProbe.cpp
    Water.h Water.cpp
    ShadowAtlas.h ShadowAtlas.cpp
    ai/BehaviorTree.h ai/BehaviorTree.cpp
    ai/Perception.h ai/Perception.cpp
    ai/StateMachine.h
    Localization.h Localization.cpp
    dialogue/Dialogue.h dialogue/Dialogue.cpp
    dialogue/DialogueAsset.h dialogue/DialogueAsset.cpp
    nav/FlowField.h nav/FlowField.cpp
    nav/AStar.h nav/AStar.cpp
    nav/GridHierarchy.h nav/GridHierarchy.cpp
    nav/GridPath.h nav/GridPath.cpp
    nav/GridScratch.h
    nav/HierarchySearch.h nav/HierarchySearch.cpp
    nav/AgentStep.h
    nav/GridSearch.h
    nav/HexGrid.h nav/HexGrid.cpp
    nav/JumpPoints.h nav/JumpPoints.cpp
    nav/NavAgent.h nav/NavAgent.cpp
    nav/NavMesh.h nav/NavMesh.cpp
    nav/NavVolume.h nav/NavVolume.cpp
    nav/OpenList.h nav/OpenList.cpp
    Log.h Log.cpp
    Module.h
    CpuTicks.h CpuTicks.cpp
    ProfileSite.h
    Profiler.h Profiler.cpp
    Inspect.h Inspect.cpp
    Random.h
    SpscQueue.h
    Clock.h Clock.cpp
    CrashReport.h CrashReport.cpp
    Replay.h Replay.cpp
    ColorVision.h ColorVision.cpp
    FrameLimiter.h FrameLimiter.cpp
    EventBus.h EventBus.cpp
    FlyController.h FlyController.cpp
    CameraMotion.h CameraMotion.cpp
    ChaseCamera.h ChaseCamera.cpp
    ThirdPersonCamera.h ThirdPersonCamera.cpp
    Time.h
    Timer.h Timer.cpp
    Tween.h Tween.cpp
    Sequence.h Sequence.cpp
    math/Easing.h
    math/Geometry.h math/Geometry.cpp
    math/Lod.h math/Lod.cpp
    math/OcclusionBuffer.h math/OcclusionBuffer.cpp
    math/ShadowCascades.h math/ShadowCascades.cpp
    math/Smoothing.h
    math/Spline.h math/Spline.cpp
    physics/JointDesc.h
    ecs/Camera.h ecs/Camera.cpp
    View.h View.cpp
    ecs/Entity.h
    ecs/PoolGroup.h ecs/PoolGroup.cpp
    ecs/Registry.h ecs/Registry.cpp
    ecs/Transform.h ecs/Transform.cpp
    ecs/SystemAccess.h ecs/SystemAccess.cpp
    ecs/World.h ecs/World.cpp
    world/FloatingOrigin.h world/FloatingOrigin.cpp
    world/WorldPartition.h world/WorldPartition.cpp
)
add_library(mge::core ALIAS mge_core)
set_target_properties(mge_core PROPERTIES EXPORT_NAME core)

target_include_directories(mge_core PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${miniGameEngine_BINARY_DIR}/generated/include>
    $<INSTALL_INTERFACE:include>
)
# GLM (header-only): pick up non-default include roots such as Homebrew (/opt/homebrew/include)
find_path(MGE_GLM_INCLUDE_DIR glm/glm.hpp)
if(MGE_GLM_INCLUDE_DIR AND NOT MGE_GLM_INCLUDE_DIR STREQUAL "/usr/include")
    target_include_directories(mge_core SYSTEM PUBLIC $<BUILD_INTERFACE:${MGE_GLM_INCLUDE_DIR}>)
endif()
# JobSystem (std::thread)
find_package(Threads REQUIRED)
target_link_libraries(mge_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS}) # dladdr: CrashReport.cpp
if(ANDROID)
    target_link_libraries(mge_core PUBLIC log) # Log.cpp
endif()
target_compile_features(mge_core PUBLIC cxx_std_17)
# Last resort to find assets/ from any directory (see Assets.h)
if(MGE_SOURCE_ASSET_FALLBACK)
    target_compile_definitions(mge_core PRIVATE MGE_SOURCE_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets")
endif()

if(MGE_PROFILING)
    target_compile_definitions(mge_core PUBLIC MGE_PROFILING=1)
else()
    target_compile_definitions(mge_core PUBLIC MGE_PROFILING=0)
endif()

if(MGE_COUNT_ALLOCATIONS)
    target_compile_definitions(mge_core PUBLIC MGE_COUNT_ALLOCATIONS=1)
endif()

if(MGE_TRACY)
    target_compile_definitions(mge_core PUBLIC TRACY_ENABLE)
    target_link_libraries(mge_core PUBLIC TracyClient)
endif()

mge_set_warnings(mge_core)

mge_install_headers(core
    world/FloatingOrigin.h
    world/WorldPartition.h
    dialogue/Dialogue.h
    dialogue/DialogueAsset.h
    serial/Reflection.h
    serial/Scene.h
    serial/SceneInstance.h
    serial/SaveFile.h
    Allocations.h
    ParallelSort.h
    ScratchVector.h
    Application.h
    System.h
    Assets.h
    AssetManager.h
    AssetPack.h
    Camera2D.h
    2d/SpriteSheet.h
    2d/Tilemap.h
    2d/Lighting2D.h
    2d/Rig2D.h
    2d/DragonBones.h
    anim/AnimationClip.h
    anim/Animator.h
    anim/Ik.h
    anim/Morph.h
    anim/Face.h
    anim/BodyGesture.h
    anim/Attention.h
    anim/SpringBones.h
    anim/LipSync.h
    anim/Overlay.h
    anim/Staging.h
    anim/AnimatorPose.h
    anim/RootMotion.h
    anim/Skeleton.h
    Json.h
    Input.h
    Touch.h
    InputGlyph.h
    InputMath.h
    Jobs.h
    Log.h
    Module.h
    CpuTicks.h
    ProfileSite.h
    Profiler.h
    Inspect.h
    Random.h
    SpscQueue.h
    TaskGraph.h
    Clock.h
    CrashReport.h
    ColorVision.h
    Replay.h
    FrameLimiter.h
    EventBus.h
    FlyController.h
    CameraMotion.h
    ChaseCamera.h
    ThirdPersonCamera.h
    Time.h
    Timer.h
    Tween.h
    Sequence.h
    math/Easing.h
    math/Geometry.h
    math/Lod.h
    math/OcclusionBuffer.h
    math/ShadowCascades.h
    math/Smoothing.h
    math/Spline.h
    physics/JointDesc.h
    ecs/Camera.h
    View.h
    ecs/Entity.h
    ecs/PoolGroup.h
    ecs/Registry.h
    ecs/Transform.h
    ecs/SystemAccess.h
    ecs/World.h
    Particles.h
    LocalLights.h
    LightGrid.h
    Decals.h
    ReflectionProbe.h
    Water.h
    ShadowAtlas.h
    ai/BehaviorTree.h
    ai/Perception.h
    ai/StateMachine.h
    Localization.h
    nav/FlowField.h
    nav/GridHierarchy.h
    nav/GridPath.h
    nav/HexGrid.h
    nav/NavAgent.h
    nav/NavMesh.h
    nav/NavVolume.h
)
