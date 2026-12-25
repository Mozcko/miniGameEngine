#pragma once

#include "Base.h"

#include <mge/audio/AudioModule.h>
#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Log.h>
#include <mge/core/Time.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuMesh.h>
#include <mge/gpu/GpuModule.h>
#include <mge/gpu/GpuResourceTracker.h>
#include <mge/graphics/DayNight.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/Sky.h>
#include <mge/graphics/Texture2D.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>
#include <mge/platform/PlatformModule.h>
#include <mge/procgen/MeshData.h>
#include <mge/procgen/Primitives.h>
#include <mge/synth/Mixer.h>
#include <mge/synth/Music.h>
#include <mge/synth/Offline.h>
#include <mge/synth/Sfx.h>
#include <mge/voxel/Block.h>
#include <mge/voxel/Chunk.h>
#include <mge/voxel/VoxelRaycast.h>
#include <mge/voxel/VoxelWorld.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace mge::python {

    // The solid blocks of a Python VoxelWorld (TypeError for anything else), for as long as it lives. Loads
    // the chunks that it is asked about.
    mge::SolidQuery solidQueryOf(nanobind::handle voxels);

} // namespace mge::python
