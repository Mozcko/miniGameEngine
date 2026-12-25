# Physics module (headless: core + procgen + voxel). Always built, even without modules.
add_library(mge_physics STATIC
    GridQuery.h
    VoxelNav.h
    VoxelRaycast.h
    VoxelCollision.h VoxelCollision.cpp
    CharacterController.h CharacterController.cpp
    MeshCollider.h MeshCollider.cpp
    CollisionWorld.h CollisionWorld.cpp
    CapsuleCharacterController.h CapsuleCharacterController.cpp
    RootMotionSystem.h RootMotionSystem.cpp
    SpatialHash.h SpatialHash.cpp
    RigidBody.h RigidBody.cpp
    Rebase.h Rebase.cpp
    PhysicsReflection.h PhysicsReflection.cpp
    Narrowphase.h Narrowphase.cpp
    RotatingBodies.h RotatingBodies.cpp
    SleepingBodies.h SleepingBodies.cpp
    SoftBodies.h SoftBodies.cpp
    SoftBody.h SoftBody.cpp
    SolverBody.h
    Joints.h Joints.cpp
    ShapeRaycast.h ShapeRaycast.cpp
    Vehicle.h Vehicle.cpp
    Vehicles.h Vehicles.cpp
    PhysicsWorld.h PhysicsWorld.cpp
    TileCollision2D.h TileCollision2D.cpp
    KinematicController2D.h KinematicController2D.cpp
    Collision2D.h Collision2D.cpp
    Narrowphase2D.h Narrowphase2D.cpp
    Joints2D.h Joints2D.cpp
    RotatingBodies2D.h RotatingBodies2D.cpp
    PhysicsWorld2D.h PhysicsWorld2D.cpp
)
add_library(mge::physics ALIAS mge_physics)
set_target_properties(mge_physics PROPERTIES EXPORT_NAME physics)
target_include_directories(mge_physics PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_physics PUBLIC mge_core mge_procgen mge_voxel)
mge_set_warnings(mge_physics)

# For <mge/mge.h>: anything linking this module sees MGE_HAS_PHYSICS
target_compile_definitions(mge_physics INTERFACE MGE_HAS_PHYSICS=1)

mge_install_headers(physics
    Rebase.h
    PhysicsReflection.h
    CapsuleCharacterController.h
    CharacterController.h
    Collision2D.h
    CollisionWorld.h
    GridQuery.h
    KinematicController2D.h
    MeshCollider.h
    PhysicsWorld.h
    PhysicsWorld2D.h
    RigidBody.h
    RootMotionSystem.h
    SoftBody.h
    SpatialHash.h
    TileCollision2D.h
    Vehicle.h
    VoxelCollision.h
    VoxelNav.h
    VoxelRaycast.h
)
