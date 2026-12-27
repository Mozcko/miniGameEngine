#!/usr/bin/env python3
"""Report C API parity: which ``mge_xxx`` functions each binding exposes.

Compares the ``MGE_C_API`` function declarations in ``src/mge/c/mge_c.h``
with what each language binding uses:

- Rust: names referenced in ``bindings/rust/mge/src/*.rs``.
- C#: ``EntryPoint = "mge_..."`` values in ``bindings/csharp/Mge/*.cs``.
- Python: methods listed in ``bindings/python/mge/_mge.pyi``, mapped from
  the C names with the explicit ``PYTHON_MAP`` table below (the Python
  binding wraps the C++ engine with idiomatic method names, so most names
  differ from the C spelling).

Functions listed in ``scripts/bindings-parity-ignore.txt`` are intentionally
C-only and are excluded from the table and the coverage numbers.

Usage:
    python3 scripts/bindings-parity.py [--json] [--fail-under <percent> [--binding rust ...]]
    python3 scripts/bindings-parity.py --json | python3 -m json.tool

The report always exits 0 unless ``--fail-under`` is given and some
binding's coverage is below the threshold.
"""

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

HEADER = ROOT / "src/mge/c/mge_c.h"
RUST_SOURCES = sorted((ROOT / "bindings/rust/mge/src").glob("*.rs"))
CSHARP_SOURCES = sorted((ROOT / "bindings/csharp/Mge").glob("*.cs"))
PYTHON_STUB = ROOT / "bindings/python/mge/_mge.pyi"
IGNORE_FILE = Path(__file__).resolve().parent / "bindings-parity-ignore.txt"

BINDINGS = ("rust", "csharp", "python")

# C function name -> "Class.method" in bindings/python/mge/_mge.pyi.
# Only functions the Python binding exposes are listed here; a C function
# with no entry is reported as missing from Python.
PYTHON_MAP = {
    # Application / time.
    "mge_app_run": "Application.run",
    "mge_app_request_stop": "Application.request_stop",
    "mge_time_delta": "Time.delta",
    "mge_time_fixed_delta": "Time.fixed_delta",
    "mge_time_alpha": "Time.alpha",
    "mge_time_elapsed": "Time.elapsed",
    "mge_time_frame_count": "Time.frame_count",
    "mge_time_set_scale": "Time.time_scale",
    # Input.
    "mge_input_bind_action": "Input.bind_action",
    "mge_input_bind_axis": "Input.bind_axis",
    "mge_input_is_action_pressed": "Input.is_action_pressed",
    "mge_input_is_action_down": "Input.is_action_down",
    "mge_input_is_action_released": "Input.is_action_released",
    "mge_input_get_axis": "Input.get_axis",
    "mge_input_mouse_delta": "Input.mouse_delta",
    "mge_input_set_cursor_lock": "Input.set_relative_mouse",
    "mge_input_gamepad_count": "Input.gamepad_count",
    "mge_input_gamepad_connected": "Input.gamepad_connected",
    "mge_input_gamepad_name": "Input.gamepad_name",
    "mge_input_gamepad_button_down": "Input.gamepad_down",
    "mge_input_gamepad_button_pressed": "Input.gamepad_pressed",
    "mge_input_gamepad_button_released": "Input.gamepad_released",
    "mge_input_gamepad_axis": "Input.gamepad_axis",
    "mge_input_gamepad_stick": "Input.gamepad_stick",
    "mge_input_gamepad_rumble": "Input.rumble",
    "mge_input_last_device": "Input.last_device",
    "mge_input_last_gamepad": "Input.last_gamepad",
    "mge_input_bind_action_gamepad": "Input.bind_action_gamepad",
    "mge_input_bind_axis_gamepad": "Input.bind_axis_gamepad",
    # Test injection helpers (same capability, Pythonic names).
    "mge_test_inject_key": "Input.inject_key",
    "mge_test_inject_gamepad": "Input.inject_gamepad",
    "mge_test_inject_gamepad_button": "Input.inject_gamepad_button",
    "mge_test_inject_gamepad_axis": "Input.inject_gamepad_axis",
    # ECS: the generic World.add/get/has/remove API serves every component
    # type (Transform, Camera, CharacterController, RigidBody and the
    # runtime-registered components from mge_component_register).
    "mge_entity_create": "World.create",
    "mge_entity_destroy": "World.destroy",
    "mge_entity_is_valid": "World.is_alive",
    "mge_transform_set": "World.add",
    "mge_transform_get": "World.get",
    "mge_transform_has": "World.has",
    "mge_transform_remove": "World.remove",
    "mge_camera_set": "World.add",
    "mge_camera_get": "World.get",
    "mge_camera_has": "World.has",
    "mge_camera_remove": "World.remove",
    "mge_character_controller_set": "World.add",
    "mge_character_controller_get": "World.get",
    "mge_character_controller_has": "World.has",
    "mge_character_controller_remove": "World.remove",
    "mge_rigid_body_set": "World.add",
    "mge_rigid_body_get": "World.get",
    "mge_rigid_body_has": "World.has",
    "mge_rigid_body_remove": "World.remove",
    "mge_rigid_body_desc_default": "RigidBody",
    "mge_rigid_body_set_desc": "World.add",
    "mge_rigid_body_get_desc": "World.get",
    "mge_rigid_body_set_velocity": "RigidBody.angular_velocity",
    "mge_rigid_body_apply_impulse": "RigidBody.apply_impulse",
    "mge_rigid_body_wake": "RigidBody.wake",
    "mge_rigid_body_add_force": "RigidBody.add_force",
    "mge_collision_mesh_create": "CollisionMesh",
    "mge_collision_mesh_destroy": "CollisionMesh",
    "mge_physics_world_create": "PhysicsWorld",
    "mge_physics_world_destroy": "PhysicsWorld",
    "mge_physics_world_set_substeps": "PhysicsWorld.substeps",
    "mge_physics_world_set_sleep": "PhysicsWorld.sleep_velocity",
    "mge_physics_world_sleeping_count": "PhysicsWorld.sleeping_count",
    "mge_physics_world_set_wind": "PhysicsWorld.wind",
    "mge_physics_world_set_soft_substeps": "PhysicsWorld.soft_substeps",
    "mge_physics_world_step": "PhysicsWorld.step",
    "mge_physics_world_raycast": "PhysicsWorld.raycast",
    "mge_vehicle_desc_default": "Vehicle",
    "mge_vehicle_wheel_default": "VehicleWheel",
    "mge_vehicle_car_wheels": "Vehicle.car",
    "mge_vehicle_set": "World.add",
    "mge_vehicle_has": "World.has",
    "mge_vehicle_remove": "World.remove",
    "mge_vehicle_set_input": "Vehicle.throttle",
    "mge_vehicle_set_grip": "Vehicle.set_grip",
    "mge_vehicle_get_state": "Vehicle.speed",
    "mge_vehicle_get_wheel": "Vehicle.wheels",
    "mge_terrain_create": "Terrain",
    "mge_terrain_create_from_png": "Terrain.from_png",
    "mge_terrain_destroy": "Terrain",
    "mge_terrain_get_size": "Terrain.size",
    "mge_terrain_set_origin": "Terrain.origin",
    "mge_terrain_set_heights": "Terrain.set_heights",
    "mge_terrain_get_heights": "Terrain.heights",
    "mge_terrain_noise_default": "Terrain.add_noise",
    "mge_terrain_add_noise": "Terrain.add_noise",
    "mge_terrain_raise": "Terrain.raise_ground",
    "mge_terrain_flatten": "Terrain.flatten",
    "mge_terrain_smooth": "Terrain.smooth",
    "mge_terrain_height_at": "Terrain.height_at",
    "mge_terrain_normal_at": "Terrain.normal_at",
    "mge_terrain_raycast": "Terrain.raycast",
    "mge_terrain_paint": "Terrain.paint",
    "mge_terrain_rule_default": "TerrainRule",
    "mge_terrain_apply_rules": "Terrain.apply_rules",
    "mge_terrain_layer_at": "Terrain.layer_at",
    "mge_terrain_settings_default": "Terrain.set_look",
    "mge_terrain_set_settings": "Terrain.set_look",
    "mge_terrain_layer_default": "Terrain.set_layer",
    "mge_terrain_set_layer": "Terrain.set_layer",
    "mge_renderer_draw_terrain": "Renderer.draw_terrain",
    "mge_rigid_body_set_terrain": "Terrain.rigid_body",
    "mge_terrain_move_capsule": "Terrain.move_capsule",
    "mge_soft_body_desc_default": "SoftBody",
    "mge_soft_body_set_rope": "SoftBody.rope",
    "mge_soft_body_set_cloth": "SoftBody.cloth",
    "mge_soft_body_set_desc": "SoftBody.stiffness",
    "mge_soft_body_has": "World.has",
    "mge_soft_body_remove": "World.remove",
    "mge_soft_body_pin": "SoftBody.pin",
    "mge_soft_body_unpin": "SoftBody.unpin",
    "mge_soft_body_wake": "SoftBody.wake",
    "mge_soft_body_shift": "SoftBody.shift",
    "mge_soft_body_get_state": "SoftBody.sleeping",
    "mge_soft_body_positions": "SoftBody.positions",
    "mge_soft_mesh_options_default": "Mesh.update_soft_body",
    "mge_soft_body_update_mesh": "Mesh.update_soft_body",
    "mge_mesh_create_dynamic": "Mesh.create_dynamic",
    "mge_attribute_default": "Attribute",
    "mge_modifier_default": "AttributeModifier",
    "mge_attributes_define": "Attributes.define",
    "mge_attributes_remove": "Attributes.remove",
    "mge_attributes_count": "Attributes.__len__",
    "mge_attributes_get": "Attributes.attributes",
    "mge_attributes_value": "Attributes.value",
    "mge_attributes_base": "Attributes.base",
    "mge_attributes_set_base": "Attributes.set_base",
    "mge_attributes_change": "Attributes.change",
    "mge_attributes_add_modifier": "Attributes.add_modifier",
    "mge_attributes_remove_modifier": "Attributes.remove_modifier",
    "mge_attributes_remove_modifiers": "Attributes.remove_modifiers",
    "mge_attributes_update_modifier": "Attributes.update_modifier",
    "mge_attributes_modifier_count": "Attributes.modifiers",
    "mge_attributes_get_modifier": "Attributes.modifiers",
    "mge_attributes_on_change": "Application.on_attribute_change",
    "mge_abilities_load": "AbilitySystem.load",
    "mge_abilities_add": "AbilitySystem.add",
    "mge_ability_grant": "Abilities.grant",
    "mge_ability_revoke": "Abilities.revoke",
    "mge_ability_count": "Abilities.known",
    "mge_ability_name": "Abilities.known",
    "mge_ability_cast": "AbilitySystem.cast",
    "mge_ability_can_cast": "AbilitySystem.can_cast",
    "mge_ability_cancel": "AbilitySystem.cancel",
    "mge_ability_casting": "Abilities.casting",
    "mge_ability_get_status": "AbilitySystem.status",
    "mge_effect_apply": "AbilitySystem.apply",
    "mge_effect_remove": "AbilitySystem.remove",
    "mge_effect_remove_tagged": "AbilitySystem.remove_tagged",
    "mge_effect_remove_id": "AbilitySystem.remove_id",
    "mge_effect_count": "Abilities.effects",
    "mge_effect_get": "Abilities.effects",
    "mge_tag_add": "Abilities.add_tag",
    "mge_tag_remove": "Abilities.remove_tag",
    "mge_tag_has": "Abilities.has_tag",
    "mge_abilities_on_event": "Application.on_ability_event",
    "mge_items_load": "ItemSystem.load",
    "mge_items_add": "ItemSystem.add",
    "mge_items_on_event": "Application.on_item_event",
    "mge_item_get_info": "ItemSystem.item",
    "mge_inventory_add_slots": "Inventory.add_slots",
    "mge_inventory_add_equipment": "Inventory.add_equipment",
    "mge_inventory_slot_count": "Inventory.slots",
    "mge_inventory_get_slot": "Inventory.slots",
    "mge_inventory_find": "Inventory.find",
    "mge_inventory_count": "Inventory.count",
    "mge_inventory_room": "ItemSystem.room",
    "mge_inventory_give": "ItemSystem.give",
    "mge_inventory_give_instance": "ItemSystem.give",
    "mge_inventory_take": "ItemSystem.take",
    "mge_inventory_discard": "ItemSystem.discard",
    "mge_inventory_move": "ItemSystem.move",
    "mge_inventory_split": "ItemSystem.split",
    "mge_inventory_equip": "ItemSystem.equip",
    "mge_inventory_unequip": "ItemSystem.unequip",
    "mge_inventory_use": "ItemSystem.use",
    "mge_inventory_sort": "ItemSystem.sort",
    "mge_inventory_weight": "ItemSystem.weight",
    "mge_quests_load": "QuestLog.load",
    "mge_quests_add": "QuestLog.add",
    "mge_quests_on_event": "Application.on_quest_event",
    "mge_quest_can_start": "QuestLog.can_start",
    "mge_quest_start": "QuestLog.start",
    "mge_quest_complete": "QuestLog.complete",
    "mge_quest_fail": "QuestLog.fail",
    "mge_quest_reset": "QuestLog.reset",
    "mge_quests_report": "QuestLog.report",
    "mge_quests_set_number": "QuestLog.set",
    "mge_quests_set_bool": "QuestLog.set",
    "mge_quests_set_string": "QuestLog.set",
    "mge_quests_get_number": "QuestLog.get",
    "mge_quests_get_bool": "QuestLog.get",
    "mge_quests_get_string": "QuestLog.get",
    "mge_quest_get_state": "QuestLog.state",
    "mge_quests_count": "QuestLog.started",
    "mge_quests_name": "QuestLog.started",
    "mge_quest_get_info": "QuestLog.quest",
    "mge_quest_get_objective": "Quest.objectives",
    "mge_quests_save": "QuestLog.save",
    "mge_quests_restore": "QuestLog.restore",
    "mge_quests_share_with_dialogue": "QuestLog.share_with_dialogue",
    "mge_quests_run_command": "QuestLog.run_command",
    "mge_fog_create": "FogOfWar",
    "mge_fog_destroy": "FogOfWar",
    "mge_fog_set_height": "FogOfWar.set_height",
    "mge_fog_share_sight": "FogOfWar.share_sight",
    "mge_fog_get_state": "FogOfWar.state",
    "mge_fog_look": "FogOfWar.look",
    "mge_fog_forget": "FogOfWar.forget",
    "mge_fog_viewer_set": "World.add",
    "mge_fog_update": "FogOfWar.update",
    "mge_fog_explore": "FogOfWar.explore",
    "mge_fog_explore_all": "FogOfWar.explore_all",
    "mge_fog_save": "FogOfWar.save",
    "mge_fog_load": "FogOfWar.load",
    "mge_fog_update_picture": "FogPicture.update",
    "mge_fog_pixels": "FogPicture.pixels",
    "mge_selectable_set": "World.add",
    "mge_selectable_get": "World.get",
    "mge_screen_view_get": "Application.screen_view",
    "mge_screen_view_project": "ScreenView.project",
    "mge_screen_view_ground": "ScreenView.ground",
    "mge_screen_view_entity_at": "ScreenView.entity_at",
    "mge_selection_create": "Selection",
    "mge_selection_destroy": "Selection",
    "mge_selection_click": "Selection.click",
    "mge_selection_box": "Selection.box",
    "mge_selection_kind_at": "Selection.kind_at",
    "mge_selection_set": "Selection.select",
    "mge_selection_entities": "Selection.entities",
    "mge_selection_store": "Selection.store",
    "mge_selection_recall": "Selection.recall",
    "mge_nav_agent_default": "NavAgent",
    "mge_nav_agent_set": "World.add",
    "mge_nav_agent_get": "World.get",
    "mge_formation_offsets": "formation_offsets",
    "mge_move_options_default": "GroupOrders.move",
    "mge_group_orders_create": "GroupOrders",
    "mge_group_orders_destroy": "GroupOrders",
    "mge_group_orders_set_cost": "GroupOrders.set_cost",
    "mge_group_orders_move": "GroupOrders.move",
    "mge_group_orders_stop": "GroupOrders.stop",
    "mge_group_orders_step": "GroupOrders.step",
    "mge_unit_moves": "UnitOrders.places",
    "mge_unit_set_hold": "UnitOrders.hold",
    "mge_joint_desc_default": "JointDesc",
    "mge_joint_add": "PhysicsWorld.add_joint",
    "mge_joint_remove": "PhysicsWorld.remove_joint",
    "mge_joint_exists": "PhysicsWorld.joint_exists",
    "mge_joint_set_motor": "PhysicsWorld.set_motor",
    "mge_joint_position": "PhysicsWorld.joint_position",
    "mge_physics_world_broken_joints": "PhysicsWorld.broken_joints",
    "mge_physics_world_shift_origin": "PhysicsWorld.shift_origin",
    "mge_body2d_desc_default": "RigidBody2D",
    "mge_body2d_set_desc": "World.add",
    "mge_body2d_get_desc": "World.get",
    "mge_body2d_remove": "World.remove",
    "mge_body2d_set_velocity": "RigidBody2D.angular_velocity",
    "mge_body2d_apply_impulse": "RigidBody2D.apply_impulse",
    "mge_body2d_wake": "RigidBody2D.wake",
    "mge_physics2d_world_create": "PhysicsWorld2D",
    "mge_physics2d_world_destroy": "PhysicsWorld2D",
    "mge_physics2d_world_set_substeps": "PhysicsWorld2D.substeps",
    "mge_physics2d_world_set_unit": "PhysicsWorld2D.unit",
    "mge_physics2d_world_set_sleep": "PhysicsWorld2D.sleep_velocity",
    "mge_physics2d_world_sleeping_count": "PhysicsWorld2D.sleeping_count",
    "mge_physics2d_world_set_tiles": "PhysicsWorld2D.set_tiles",
    "mge_physics2d_world_step": "PhysicsWorld2D.step",
    "mge_physics2d_world_raycast": "PhysicsWorld2D.raycast",
    "mge_physics2d_world_trigger_events": "PhysicsWorld2D.trigger_events",
    "mge_physics2d_world_broken_joints": "PhysicsWorld2D.broken_joints",
    "mge_joint2d_desc_default": "Joint2DDesc",
    "mge_joint2d_add": "PhysicsWorld2D.add_joint",
    "mge_joint2d_remove": "PhysicsWorld2D.remove_joint",
    "mge_joint2d_exists": "PhysicsWorld2D.joint_exists",
    "mge_joint2d_set_motor": "PhysicsWorld2D.set_motor",
    "mge_joint2d_angle": "PhysicsWorld2D.joint_angle",
    "mge_component_register": "World.add",
    "mge_component_add": "World.add",
    "mge_component_get": "World.get",
    "mge_component_has": "World.has",
    "mge_component_remove": "World.remove",
    "mge_component_each": "World.each",
    "mge_system_add": "World.add_system",
    # Meshes / rendering / UI.
    "mge_mesh_create_cube": "Mesh.create_cube",
    "mge_mesh_create_sphere": "Mesh.create_sphere",
    "mge_mesh_create_plane": "Mesh.create_plane",
    "mge_mesh_create_cylinder": "Mesh.create_cylinder",
    "mge_mesh_upload": "Mesh.upload",
    "mge_mesh_destroy": "Mesh.destroy",
    "mge_renderer_draw_mesh": "Renderer.draw_mesh",
    "mge_renderer_set_lighting": "Renderer.set_lighting",
    "mge_renderer_set_camera": "Renderer.set_camera",
    "mge_sky_set_time_of_day": "Renderer.set_time_of_day",
    "mge_sky_advance_time": "Renderer.advance_time",
    "mge_ui_rect": "Renderer.draw_rect",
    "mge_ui_rect_outline": "Renderer.draw_rect_outline",
    "mge_ui_line": "Renderer.draw_line",
    "mge_ui_text": "Renderer.draw_text",
    "mge_ui_image": "Renderer.draw_image",
    "mge_texture_create_rgba": "Texture2D.create_rgba",
    "mge_texture_destroy": "Texture2D.destroy",
    # Audio.
    "mge_audio_sfx_create_preset": "Audio.create_sfx",
    "mge_audio_sfx_create_custom": "Audio.create_sfx_custom",
    "mge_audio_sample_load_wav": "Audio.load_wav",
    "mge_audio_sample_destroy": "Sample.destroy",
    "mge_audio_sample_frame_count": "Sample.frame_count",
    "mge_audio_sample_rms": "Sample.rms",
    "mge_audio_play": "Audio.play",
    "mge_audio_song_play": "Audio.play_song",
    "mge_audio_song_stop": "Audio.stop_song",
    "mge_audio_set_master_volume": "Audio.set_master_volume",
    "mge_audio_set_sfx_volume": "Audio.set_sfx_volume",
    "mge_audio_set_music_volume": "Audio.set_music_volume",
    "mge_audio_set_mute": "Audio.set_mute",
    # Voxel: creation/destruction is the class constructor / GC in Python.
    "mge_block_registry_create": "BlockRegistry.__init__",
    "mge_block_registry_destroy": "BlockRegistry.__init__",
    "mge_block_register": "BlockRegistry.register_block",
    "mge_voxel_world_create": "VoxelWorld.__init__",
    "mge_voxel_world_destroy": "VoxelWorld.__init__",
    "mge_voxel_world_get_block": "VoxelWorld.get_block",
    "mge_voxel_world_set_block": "VoxelWorld.set_block",
    "mge_voxel_world_raycast": "VoxelWorld.raycast",
    # Localization and dialogue: lifetime is the object's (constructor / garbage collection).
    "mge_localization_create": "Localization.__init__",
    "mge_localization_destroy": "Localization.__init__",
    "mge_localization_load_csv": "Localization.load_csv",
    "mge_localization_load_csv_file": "Localization.load_csv_file",
    "mge_localization_set_language": "Localization.set_language",
    "mge_localization_language": "Localization.language",
    "mge_tr": "Localization.tr",
    "mge_tr_plural": "Localization.tr_plural",
    "mge_dialogue_create": "Dialogue.__init__",
    "mge_dialogue_load": "Dialogue.load",
    "mge_dialogue_destroy": "Dialogue.__init__",
    "mge_dialogue_has_node": "Dialogue.has_node",
    "mge_dialogue_start": "Dialogue.start",
    "mge_dialogue_advance": "Dialogue.advance",
    "mge_dialogue_current_step": "Dialogue.current_step",
    "mge_dialogue_line_text": "Dialogue.line_text",
    "mge_dialogue_line_speaker": "Dialogue.line_speaker",
    "mge_dialogue_line_id": "Dialogue.line_id",
    "mge_dialogue_option_count": "Dialogue.option_count",
    "mge_dialogue_option_text": "Dialogue.option_text",
    "mge_dialogue_option_available": "Dialogue.option_available",
    "mge_dialogue_choose": "Dialogue.choose",
    "mge_dialogue_command_name": "Dialogue.command_name",
    "mge_dialogue_command_arg_count": "Dialogue.command_arg_count",
    "mge_dialogue_command_arg": "Dialogue.command_arg",
    "mge_dialogue_set_number": "Dialogue.set_number",
    "mge_dialogue_set_bool": "Dialogue.set_bool",
    "mge_dialogue_set_string": "Dialogue.set_string",
    "mge_dialogue_get_number": "Dialogue.get_number",
    "mge_dialogue_get_bool": "Dialogue.get_bool",
    "mge_dialogue_get_string": "Dialogue.get_string",
    "mge_dialogue_visit_count": "Dialogue.visit_count",
    "mge_dialogue_set_localization": "Dialogue.set_localization",
    "mge_dialogue_save": "Dialogue.save",
    "mge_dialogue_restore": "Dialogue.restore",
    # Tweens, sequences and events: tweens and the event bus are Application methods.
    "mge_ease_apply": "ease",
    "mge_tween_play": "Application.tween",
    "mge_tween_cancel": "Application.cancel_tween",
    "mge_tween_is_active": "Application.tween_active",
    "mge_tween_count": "Application.tween_count",
    "mge_sequence_create": "Sequence.__init__",
    "mge_sequence_destroy": "Sequence.__init__",
    "mge_sequence_wait": "Sequence.wait",
    "mge_sequence_call": "Sequence.call",
    "mge_sequence_during": "Sequence.during",
    "mge_sequence_wait_until": "Sequence.wait_until",
    "mge_sequence_set_loop": "Sequence.set_loop",
    "mge_sequence_play": "Sequence.play",
    "mge_sequence_stop": "Sequence.stop",
    "mge_sequence_finished": "Sequence.finished",
    "mge_event_subscribe": "Application.subscribe",
    "mge_event_unsubscribe": "Application.unsubscribe",
    "mge_event_emit": "Application.emit",
    "mge_event_publish": "Application.publish",
    # Camera rigs: config structs are ThirdPersonConfig objects, lifetime is the object's.
    "mge_third_person_config_default": "ThirdPersonConfig.__init__",
    "mge_third_person_camera_create": "ThirdPersonCamera.__init__",
    "mge_third_person_camera_destroy": "ThirdPersonCamera.__init__",
    "mge_third_person_camera_update": "ThirdPersonCamera.update",
    "mge_third_person_camera_snap": "ThirdPersonCamera.snap",
    "mge_third_person_camera_position": "ThirdPersonCamera.position",
    "mge_third_person_camera_flat_forward": "ThirdPersonCamera.flat_forward",
    "mge_third_person_camera_right": "ThirdPersonCamera.right",
    "mge_third_person_camera_view": "ThirdPersonCamera.view",
    "mge_third_person_camera_apply": "ThirdPersonCamera.apply",
    "mge_chase_config_default": "ChaseConfig.__init__",
    "mge_chase_camera_create": "ChaseCamera.__init__",
    "mge_chase_camera_destroy": "ChaseCamera.__init__",
    "mge_chase_camera_update": "ChaseCamera.update",
    "mge_chase_camera_snap": "ChaseCamera.snap",
    "mge_chase_camera_position": "ChaseCamera.position",
    "mge_chase_camera_view": "ChaseCamera.view",
    "mge_chase_camera_fov": "ChaseCamera.fov",
    "mge_chase_camera_apply": "ChaseCamera.apply",
    "mge_chase_camera_set_look_back": "ChaseCamera.look_back",
    "mge_camera2d_create": "Camera2D.__init__",
    "mge_camera2d_destroy": "Camera2D.__init__",
    "mge_camera2d_set_viewport": "Camera2D.set_viewport",
    "mge_camera2d_set_position": "Camera2D.position",
    "mge_camera2d_get_position": "Camera2D.position",
    "mge_camera2d_set_zoom": "Camera2D.zoom",
    "mge_camera2d_set_follow": "Camera2D.set_follow",
    "mge_camera2d_set_bounds": "Camera2D.set_bounds",
    "mge_camera2d_follow": "Camera2D.follow",
    "mge_camera2d_shake": "Camera2D.shake",
    "mge_camera2d_update": "Camera2D.update",
    "mge_camera2d_world_to_screen": "Camera2D.world_to_screen",
    "mge_camera2d_screen_to_world": "Camera2D.screen_to_world",
    # Navigation: option structs are keyword arguments with the same defaults.
    "mge_nav_query_options_default": "NavMesh.find_path",
    "mge_grid_path_options_default": "find_grid_path",
    "mge_navmesh_build": "NavMesh.__init__",
    "mge_navmesh_destroy": "NavMesh.__init__",
    "mge_navmesh_triangle_count": "NavMesh.triangle_count",
    "mge_navmesh_region_count": "NavMesh.region_count",
    "mge_navmesh_add_link": "NavMesh.add_link",
    "mge_navmesh_find_path": "NavMesh.find_path",
    "mge_navmesh_raycast": "NavMesh.raycast",
    "mge_navmesh_find_nearest": "NavMesh.find_nearest",
    "mge_grid_find_path": "find_grid_path",
    "mge_flow_field_build": "FlowField.__init__",
    "mge_flow_field_destroy": "FlowField.__init__",
    "mge_flow_field_distance": "FlowField.distance",
    "mge_flow_field_next": "FlowField.next",
    "mge_flow_field_direction": "FlowField.direction",
    "mge_flow_field_sample": "FlowField.sample",
    "mge_grid_hierarchy_options_default": "GridHierarchy.__init__",
    "mge_grid_hierarchy_create": "GridHierarchy.__init__",
    "mge_grid_hierarchy_destroy": "GridHierarchy.__init__",
    "mge_grid_hierarchy_set_cost": "GridHierarchy.set_cost",
    "mge_grid_hierarchy_update": "GridHierarchy.update",
    "mge_grid_hierarchy_find_path": "GridHierarchy.find_path",
    "mge_grid_hierarchy_connected": "GridHierarchy.connected",
    "mge_nav_volume_settings_default": "NavVolume.__init__",
    "mge_nav_volume_create": "NavVolume.__init__",
    "mge_nav_volume_create_from_triangles": "NavVolume.from_triangles",
    "mge_nav_volume_destroy": "NavVolume.__init__",
    "mge_nav_volume_set_solid": "NavVolume.set_solid",
    "mge_nav_volume_update": "NavVolume.update",
    "mge_nav_volume_is_free": "NavVolume.is_free",
    "mge_nav_volume_find_path": "NavVolume.find_path",
    "mge_nav_volume_raycast": "NavVolume.raycast",
    # Scenes: register_component names the fields of a Python component class.
    "mge_component_add_field": "World.register_component",
    "mge_scene_save": "World.save_scene",
    "mge_scene_load": "World.load_scene",
    # Large worlds: partition settings are keyword arguments with the same defaults.
    "mge_floating_origin_create": "FloatingOrigin.__init__",
    "mge_floating_origin_destroy": "FloatingOrigin.__init__",
    "mge_floating_origin_update": "FloatingOrigin.update",
    "mge_floating_origin_get": "FloatingOrigin.origin",
    "mge_floating_origin_to_world": "FloatingOrigin.to_world",
    "mge_floating_origin_to_local": "FloatingOrigin.to_local",
    "mge_floating_origin_rebase_count": "FloatingOrigin.rebase_count",
    "mge_partition_settings_default": "CellStreamer.__init__",
    "mge_cell_streamer_create": "CellStreamer.__init__",
    "mge_cell_streamer_destroy": "CellStreamer.__init__",
    "mge_cell_streamer_update": "CellStreamer.update",
    "mge_cell_streamer_flush": "CellStreamer.flush",
    "mge_cell_streamer_resident_count": "CellStreamer.resident_count",
    "mge_cell_streamer_entity_count": "CellStreamer.entity_count",
    "mge_cell_streamer_cell_entities": "CellStreamer.cell_entities",
    # Rendering setup: lights are components; settings structs are classes with the same defaults.
    "mge_point_light_default": "PointLight.__init__",
    "mge_point_light_set": "World.add",
    "mge_point_light_get": "World.get",
    "mge_point_light_has": "World.has",
    "mge_point_light_remove": "World.remove",
    "mge_spot_light_default": "SpotLight.__init__",
    "mge_spot_light_set": "World.add",
    "mge_spot_light_get": "World.get",
    "mge_spot_light_has": "World.has",
    "mge_spot_light_remove": "World.remove",
    "mge_mesh_create_grid": "Renderer.create_plane",
    "mge_water_default": "Water.__init__",
    "mge_water_height_at": "Water.height_at",
    "mge_water_normal_at": "Water.normal_at",
    "mge_reflection_probe_default": "ReflectionProbe.__init__",
    "mge_reflection_probe_set": "World.add",
    "mge_reflection_probe_get": "World.get",
    "mge_reflection_probe_has": "World.has",
    "mge_reflection_probe_remove": "World.remove",
    "mge_renderer_draw_water": "Renderer.draw_water",
    "mge_renderer_refresh_probes": "Renderer.refresh_probes",
    "mge_renderer_set_screen_reflections": "Renderer.set_screen_reflections",
    "mge_screen_reflections_default": "ScreenReflections.__init__",
    "mge_renderer_set_volumetric_fog": "Renderer.set_volumetric_fog",
    "mge_volumetric_fog_default": "VolumetricFog.__init__",
    "mge_replay_record": "Replay.record",
    "mge_replay_play": "Replay.play",
    "mge_replay_get_mode": "Replay.mode",
    "mge_replay_value": "Replay.value",
    "mge_replay_add_state": "Replay.add_state",
    "mge_replay_frame": "Replay.frame",
    "mge_replay_frame_count": "Replay.frame_count",
    "mge_replay_diverged_at": "Replay.diverged_at",
    "mge_input_touch_count": "Input.touches",
    "mge_input_touch_get": "Input.touches",
    "mge_input_set_mouse_touch": "Input.set_mouse_touch",
    "mge_test_inject_touch": "Input.inject_touch",
    "mge_gesture_count": "Input.gestures",
    "mge_gesture_get": "Input.gestures",
    "mge_gesture_get_transform": "Input.touch_transform",
    "mge_gesture_get_settings": "Input.gesture_settings",
    "mge_gesture_set_settings": "Input.gesture_settings",
    "mge_ui_touch_stick": "Ui.touch_stick",
    "mge_ui_touch_button": "Ui.touch_button",
    "mge_ui_wants_touch": "Ui.wants_touch",
    "mge_font_load": "Font.load",
    "mge_font_destroy": "Font.load",
    "mge_font_measure": "Font.measure",
    "mge_text_effects_default": "TextEffects",
    "mge_services_create": "PlatformServices",
    "mge_services_destroy": "PlatformServices.close",
    "mge_services_params_default": "PlatformServices",
    "mge_services_backend": "PlatformServices.backend",
    "mge_services_has_overlay": "PlatformServices.has_overlay",
    "mge_services_update": "PlatformServices.update",
    "mge_services_event_count": "PlatformServices.events",
    "mge_services_get_event": "PlatformServices.events",
    "mge_services_get_score": "PlatformServices.events",
    "mge_services_player_id": "PlatformServices.player_id",
    "mge_services_player_name": "PlatformServices.player_name",
    "mge_services_language": "PlatformServices.language",
    "mge_services_set_player_name": "PlatformServices.player_name",
    "mge_services_unlock": "PlatformServices.unlock",
    "mge_services_unlocked": "PlatformServices.unlocked",
    "mge_services_reset_progress": "PlatformServices.reset_progress",
    "mge_services_stat": "PlatformServices.stat",
    "mge_services_set_stat": "PlatformServices.set_stat",
    "mge_services_add_to_stat": "PlatformServices.add_to_stat",
    "mge_services_submit_score": "PlatformServices.submit_score",
    "mge_services_request_scores": "PlatformServices.request_scores",
    "mge_services_write_file": "PlatformServices.write_file",
    "mge_services_read_file": "PlatformServices.read_file",
    "mge_services_delete_file": "PlatformServices.delete_file",
    "mge_services_file_count": "PlatformServices.files",
    "mge_services_file_name": "PlatformServices.files",
    "mge_services_set_presence": "PlatformServices.set_presence",
    "mge_services_open_overlay": "PlatformServices.open_overlay",
    "mge_services_open_url": "PlatformServices.open_url",
    "mge_services_sync": "PlatformServices.sync",
    "mge_restart_through_steam": "restart_through_steam",
    "mge_rig_load": "Rig.load",
    "mge_rig_parse": "Rig.parse",
    "mge_rig_destroy": "Rig",
    "mge_rig_texture": "Rig.texture",
    "mge_rig_clip_count": "Rig.clips",
    "mge_rig_clip_name": "Rig.clips",
    "mge_rig_clip_duration": "Rig.clip_duration",
    "mge_rig_skin_count": "Rig.skins",
    "mge_rig_skin_name": "Rig.skins",
    "mge_rig_play_params_default": "RigPlayer.play",
    "mge_rig_goal_default": "RigPlayer.set_goal",
    "mge_rig_place_default": "RigPlace",
    "mge_rig_player_create": "RigPlayer",
    "mge_rig_player_destroy": "RigPlayer",
    "mge_rig_player_update": "RigPlayer.update",
    "mge_rig_player_play": "RigPlayer.play",
    "mge_rig_player_stop": "RigPlayer.stop",
    "mge_rig_player_set_speed": "RigPlayer.set_speed",
    "mge_rig_player_set_time": "RigPlayer.set_time",
    "mge_rig_player_clip": "RigPlayer.clip",
    "mge_rig_player_time": "RigPlayer.time",
    "mge_rig_player_finished": "RigPlayer.finished",
    "mge_rig_player_set_skin": "RigPlayer.set_skin",
    "mge_rig_player_set_piece": "RigPlayer.set_piece",
    "mge_rig_player_set_color": "RigPlayer.set_color",
    "mge_rig_player_set_goal": "RigPlayer.set_goal",
    "mge_rig_player_event_count": "RigPlayer.events",
    "mge_rig_player_event": "RigPlayer.events",
    "mge_rig_player_fired": "RigPlayer.fired",
    "mge_rig_player_joint": "RigPlayer.joint",
    "mge_rig_to_local": "RigPlace.to_local",
    "mge_ui_rig": "Renderer.draw_rig",
    "mge_video_params_default": "Video.open",
    "mge_video_open": "Video.open",
    "mge_video_destroy": "Video.close",
    "mge_video_update": "Video.update",
    "mge_video_texture": "Video.texture",
    "mge_video_pixels": "Video.pixels",
    "mge_video_play": "Video.play",
    "mge_video_pause": "Video.pause",
    "mge_video_seek": "Video.seek",
    "mge_video_set_loop": "Video.loop",
    "mge_video_set_volume": "Video.volume",
    "mge_video_is_playing": "Video.playing",
    "mge_video_ended": "Video.ended",
    "mge_video_time": "Video.time",
    "mge_video_get_info": "Video.size",
    "mge_ui_text_font": "Renderer.draw_text",
    "mge_ui_set_font": "Ui.set_font",
    "mge_ui_set_text_effects": "Ui.text_effects",
    "mge_ui_set_text_scale": "Ui.text_scale",
    "mge_ui_set_high_contrast": "Ui.set_high_contrast",
    "mge_set_color_vision": "Application.set_color_vision",
    "mge_color_vision_apply": "apply_color_vision",
    "mge_contrast_ratio": "contrast_ratio",
    "mge_subtitle_settings_default": "Subtitles.settings",
    "mge_subtitle_set_settings": "Subtitles.settings",
    "mge_subtitle_say": "Subtitles.say",
    "mge_subtitle_caption": "Subtitles.caption",
    "mge_subtitle_clear": "Subtitles.clear",
    "mge_subtitle_set_speaker_color": "Subtitles.set_speaker_color",
    "mge_subtitle_count": "Subtitles.visible",
    "mge_subtitle_get": "Subtitles.visible",
    "mge_subtitle_draw": "Subtitles.draw",
    "mge_subtitle_track_load": "SubtitleTrack.load",
    "mge_subtitle_track_parse": "SubtitleTrack.parse",
    "mge_subtitle_track_destroy": "SubtitleTrack.load",
    "mge_subtitle_track_count": "SubtitleTrack.cues",
    "mge_subtitle_follow": "Subtitles.follow",
    "mge_user_data_path": "user_data_path",
    "mge_crash_reports_install": "install_crash_reports",
    "mge_crash_reports_remove": "remove_crash_reports",
    "mge_crash_reports_note": "set_crash_note",
    "mge_crash_reports_write": "write_crash_report",
    "mge_crash_reports_newest": "find_crash_reports",
    "mge_sprite_default": "Renderer.draw_sprite",
    "mge_ui_sprite": "Renderer.draw_sprite",
    "mge_texture_create_normal_map": "Texture2D.create_normal_map",
    "mge_light2d_default": "Light2D.__init__",
    "mge_lighting2d_create": "Lighting2D.__init__",
    "mge_lighting2d_destroy": "Lighting2D.__init__",
    "mge_lighting2d_set_ambient": "Lighting2D.ambient",
    "mge_lighting2d_set_depth": "Lighting2D.depth",
    "mge_lighting2d_clear": "Lighting2D.clear",
    "mge_lighting2d_add_light": "Lighting2D.add_light",
    "mge_lighting2d_add_occluder": "Lighting2D.add_occluder",
    "mge_lighting2d_add_tiles": "Lighting2D.add_tiles",
    "mge_lighting2d_build": "Lighting2D.build",
    "mge_lighting2d_light_at": "Lighting2D.light_at",
    "mge_ui_set_lighting2d": "Renderer.set_lighting_2d",
    "mge_ui_set_lit": "Renderer.set_lit",
    "mge_decal_material_default": "DecalMaterial.__init__",
    "mge_decal_material_set": "Renderer.set_decal_material",
    "mge_decal_default": "Decal.__init__",
    "mge_decal_set": "World.add",
    "mge_decal_get": "World.get",
    "mge_decal_has": "World.has",
    "mge_decal_remove": "World.remove",
    "mge_decal_place": "decal_transform",
    "mge_shadow_settings_default": "ShadowSettings.__init__",
    "mge_renderer_set_shadows": "Renderer.set_shadows",
    "mge_renderer_set_gpu_driven": "Renderer.set_gpu_driven",
    "mge_render_texture_create": "Texture2D.create_render",
    "mge_view_default": "View.__init__",
    "mge_view_set_split": "View.set_split",
    "mge_view_size": "View.size",
    "mge_view_set_entity": "View.set_entity",
    "mge_view_set_mirror": "View.set_mirror",
    "mge_renderer_add_view": "Renderer.add_view",
    "mge_renderer_set_draw_layers": "Renderer.draw_layers",
    "mge_post_settings_default": "PostSettings.__init__",
    "mge_post_settings_modern": "PostSettings.modern",
    "mge_renderer_set_post": "Renderer.set_post",
    "mge_renderer_reset_history": "Renderer.reset_history",
    "mge_renderer_get_lighting": "Renderer.get_lighting",
    "mge_renderer_draw_textured": "Renderer.draw_mesh",
    "mge_sky_set_enabled": "Renderer.sky_enabled",
    "mge_sky_get_time_of_day": "Renderer.time_of_day",
    "mge_sky_set_day_length": "Renderer.day_length",
    "mge_sky_set_auto_lighting": "Renderer.auto_lighting",
    # Assets.
    "mge_asset_pack_mount": "mount_asset_pack",
    "mge_asset_packs_unmount_all": "unmount_asset_packs",
    "mge_asset_exists": "asset_exists",
    "mge_texture_load": "Texture2D.load",
    "mge_texture_load_async": "Texture2D.load_async",
    "mge_texture_state": "Texture2D.state",
    "mge_texture_size": "Texture2D.width",
    "mge_assets_progress": "Application.assets_progress",
    "mge_assets_reset_progress": "Application.reset_assets_progress",
    "mge_assets_finish_all": "Application.finish_assets",
    # glTF models: animation calls are methods of the instance.
    "mge_model_load": "Model.load",
    "mge_model_load_memory": "Model.load_memory",
    "mge_model_destroy": "Model.destroy",
    "mge_model_node_count": "Model.node_count",
    "mge_model_mesh_count": "Model.mesh_count",
    "mge_model_clip_count": "Model.clip_count",
    "mge_model_clip_name": "Model.clip_names",
    "mge_model_clip_duration": "Model.clip_duration",
    "mge_model_find_clip": "Model.find_clip",
    "mge_model_instantiate": "Model.instantiate",
    "mge_model_find_node": "ModelInstance.find_node",
    "mge_animation_play": "ModelInstance.play",
    "mge_animation_stop": "ModelInstance.stop",
    "mge_animation_time": "ModelInstance.animation_time",
    # Acting: methods of the instance.
    "mge_overlay_clear": "ModelInstance.clear_overlay",
    "mge_overlay_play": "ModelInstance.overlay_clip",
    "mge_overlay_set_morph": "ModelInstance.overlay_morph",
    "mge_overlay_turn_joint": "ModelInstance.overlay_turn",
    "mge_gestures_load": "ModelInstance.load_gestures",
    "mge_gestures_parse": "ModelInstance.parse_gestures",
    "mge_gestures_basic": "ModelInstance.basic_gestures",
    "mge_gesture_play": "ModelInstance.gesture",
    "mge_gesture_stop": "ModelInstance.stop_gesture",
    "mge_gesture_playing": "ModelInstance.is_gesturing",
    "mge_face_load": "ModelInstance.load_face",
    "mge_face_parse": "ModelInstance.parse_face",
    "mge_face_from_model": "ModelInstance.face_from_model",
    "mge_face_feel": "ModelInstance.feel",
    "mge_face_emotion": "ModelInstance.emotion",
    "mge_face_blink": "ModelInstance.blink",
    "mge_face_lids": "ModelInstance.lids",
    "mge_face_look": "ModelInstance.look",
    "mge_face_set_idle": "ModelInstance.set_idle_face",
    "mge_attention_setup": "ModelInstance.set_attention",
    "mge_attention_look": "ModelInstance.look_at",
    "mge_attention_forget": "ModelInstance.look_away",
    "mge_attention_target": "ModelInstance.attention_target",
    "mge_attention_gaze": "ModelInstance.attention_gaze",
    "mge_attention_set_joint": "ModelInstance.set_attention_joint",
    "mge_attention_get_settings": "ModelInstance.attention_settings",
    "mge_attention_set_settings": "ModelInstance.attention_settings",
    "mge_viseme_track_load": "VisemeTrack.load",
    "mge_viseme_track_parse": "VisemeTrack.parse",
    "mge_viseme_track_from_text": "VisemeTrack.from_text",
    "mge_viseme_track_destroy": "VisemeTrack.from_text",
    "mge_viseme_track_duration": "VisemeTrack.duration",
    "mge_viseme_track_key_count": "VisemeTrack.keys",
    "mge_viseme_track_key": "VisemeTrack.keys",
    "mge_lip_sync_speak": "ModelInstance.speak",
    "mge_lip_sync_follow": "ModelInstance.follow_voice",
    "mge_lip_sync_set_level": "ModelInstance.voice_level",
    "mge_lip_sync_stop": "ModelInstance.stop_speaking",
    "mge_lip_sync_speaking": "ModelInstance.is_speaking",
    "mge_lip_sync_viseme": "ModelInstance.viseme",
    "mge_animator_controller_create": "AnimatorController.__init__",
    "mge_animator_controller_destroy": "AnimatorController.__init__",
    "mge_animator_add_parameter": "AnimatorController.add_parameter",
    "mge_animator_add_state": "AnimatorController.add_state",
    "mge_animator_add_event": "AnimatorController.add_event",
    "mge_animator_set_default_state": "AnimatorController.set_default_state",
    "mge_animator_add_transition": "AnimatorController.add_transition",
    "mge_animator_add_condition": "AnimatorController.add_condition",
    "mge_animator_attach": "ModelInstance.attach",
    "mge_animator_set_float": "ModelInstance.set_float",
    "mge_animator_set_bool": "ModelInstance.set_bool",
    "mge_animator_set_trigger": "ModelInstance.set_trigger",
    "mge_animator_current_state": "ModelInstance.state",
    "mge_animator_current_state_name": "ModelInstance.state_name",
    "mge_animator_normalized_time": "ModelInstance.normalized_time",
    "mge_animator_event_count": "ModelInstance.events",
    "mge_animator_event_name": "ModelInstance.events",
    # Particles: presets and settings are ParticleEmitterDesc.
    "mge_particle_params_preset": "ParticleEmitterDesc.preset",
    "mge_particles_create": "ParticleEmitter.__init__",
    "mge_particles_create_preset": "ParticleEmitter.__init__",
    "mge_particles_destroy": "ParticleEmitter.__init__",
    "mge_particles_set_position": "ParticleEmitter.position",
    "mge_particles_attach": "ParticleEmitter.attach",
    "mge_particles_burst": "ParticleEmitter.burst",
    "mge_particles_play": "ParticleEmitter.play",
    "mge_particles_stop": "ParticleEmitter.stop",
    "mge_particles_alive": "ParticleEmitter.alive_count",
    "mge_particles_finished": "ParticleEmitter.finished",
    # UI toolkit.
    "mge_ui_begin": "Ui.begin",
    "mge_ui_end": "Ui.end",
    "mge_ui_set_scale": "Ui.scale",
    "mge_ui_begin_panel": "Ui.begin_panel",
    "mge_ui_begin_panel_anchored": "Ui.begin_panel",
    "mge_ui_end_panel": "Ui.end_panel",
    "mge_ui_begin_row": "Ui.begin_row",
    "mge_ui_begin_column": "Ui.begin_column",
    "mge_ui_end_layout": "Ui.end_layout",
    "mge_ui_spacer": "Ui.spacer",
    "mge_ui_label": "Ui.label",
    "mge_ui_button": "Ui.button",
    "mge_ui_toggle": "Ui.toggle",
    "mge_ui_slider": "Ui.slider",
    "mge_ui_text_field": "Ui.text_field",
    "mge_ui_progress_bar": "Ui.progress_bar",
    "mge_ui_back_pressed": "Ui.back_pressed",
    "mge_ui_wants_mouse": "Ui.wants_mouse",
    "mge_ui_wants_text_input": "Ui.wants_text_input",
    "mge_ui_command_count": "Ui.command_count",
    # Errors are exceptions.
    "mge_last_error": "EngineError",
    # Networking (C handles are Python objects; events() returns what the C functions poll one by one).
    "mge_net_config_default": "NetServer",
    "mge_net_udp_open": "NetTransport.udp",
    "mge_net_transport_port": "NetTransport.port",
    "mge_net_transport_destroy": "NetTransport",
    "mge_net_simulator_create": "NetSimulator",
    "mge_net_simulator_destroy": "NetSimulator",
    "mge_net_simulator_endpoint": "NetSimulator.endpoint",
    "mge_net_simulator_set_conditions": "NetSimulator.set_conditions",
    "mge_net_simulator_advance": "NetSimulator.advance",
    "mge_net_simulator_now": "NetSimulator.now",
    "mge_net_server_create": "NetServer",
    "mge_net_server_destroy": "NetServer",
    "mge_net_server_update": "NetServer.update",
    "mge_net_server_poll": "NetServer.events",
    "mge_net_server_send": "NetServer.send",
    "mge_net_server_broadcast": "NetServer.broadcast",
    "mge_net_server_kick": "NetServer.kick",
    "mge_net_server_client_count": "NetServer.client_count",
    "mge_net_client_create": "NetClient",
    "mge_net_client_destroy": "NetClient",
    "mge_net_client_connect": "NetClient.connect",
    "mge_net_client_disconnect": "NetClient.disconnect",
    "mge_net_client_update": "NetClient.update",
    "mge_net_client_poll": "NetClient.events",
    "mge_net_client_send": "NetClient.send",
    "mge_net_client_get_state": "NetClient.state",
    "mge_net_client_get_id": "NetClient.id",
    "mge_net_client_rtt_ms": "NetClient.rtt_ms",
    "mge_replication_server_create": "ReplicationServer",
    "mge_replication_server_destroy": "ReplicationServer",
    "mge_replication_server_replicate": "ReplicationServer.replicate",
    "mge_replication_server_set_input": "ReplicationServer.set_input",
    "mge_replication_server_update": "ReplicationServer.update",
    "mge_replication_client_create": "ReplicationClient",
    "mge_replication_client_destroy": "ReplicationClient",
    "mge_replication_client_set_input": "ReplicationClient.set_input",
    "mge_replication_client_update": "ReplicationClient.update",
    "mge_replication_client_interpolate": "ReplicationClient.interpolate",
    "mge_replication_client_owned_entity": "ReplicationClient.owned_entity",
    "mge_replication_client_entity_count": "ReplicationClient.entity_count",
    # Jolt Physics.
    "mge_jolt_available": "jolt_available",
    "mge_jolt_body_desc_default": "JoltBodyDesc",
    "mge_jolt_joint_desc_default": "JoltJointDesc",
    "mge_jolt_world_create": "JoltWorld",
    "mge_jolt_world_destroy": "JoltWorld",
    "mge_jolt_world_step": "JoltWorld.step",
    "mge_jolt_world_body_count": "JoltWorld.body_count",
    "mge_jolt_body_add": "JoltWorld.add_body",
    "mge_jolt_body_remove": "JoltWorld.remove_body",
    "mge_jolt_body_get_transform": "JoltWorld.transform",
    "mge_jolt_body_set_transform": "JoltWorld.set_transform",
    "mge_jolt_body_get_velocity": "JoltWorld.velocity",
    "mge_jolt_body_set_velocity": "JoltWorld.set_velocity",
    "mge_jolt_body_add_impulse": "JoltWorld.add_impulse",
    "mge_jolt_body_add_force": "JoltWorld.add_force",
    "mge_jolt_joint_add": "JoltWorld.add_joint",
    "mge_jolt_joint_remove": "JoltWorld.remove_joint",
    "mge_jolt_joint_position": "JoltWorld.joint_position",
    "mge_jolt_joint_is_broken": "JoltWorld.joint_is_broken",
    "mge_jolt_raycast": "JoltWorld.raycast",
    "mge_jolt_component_set": "JoltWorld.set_body",
    "mge_jolt_component_body": "JoltWorld.body_of",
    "mge_jolt_world_step_app": "JoltWorld.step_world",
}


def parse_c_functions(header_path: Path) -> list[str]:
    """Return every ``mge_xxx`` function declared with ``MGE_C_API``."""
    functions: set[str] = set()
    declaration = ""
    for line in header_path.read_text(encoding="utf-8").splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        if not declaration and not stripped.startswith("MGE_C_API"):
            continue
        declaration += " " + stripped
        if ";" not in stripped:
            continue
        match = re.search(r"\b(mge_[A-Za-z0-9_]+)\s*\(", declaration)
        if match:
            functions.add(match.group(1))
        declaration = ""
    return sorted(functions)


def read_names(pattern: re.Pattern, paths: list[Path]) -> set[str]:
    """Return all names matching ``pattern`` in the given files."""
    names: set[str] = set()
    for path in paths:
        if path.is_file():
            names.update(pattern.findall(path.read_text(encoding="utf-8")))
    return names


def parse_python_methods(stub_path: Path) -> set[str]:
    """Return the ``Class``, ``Class.method`` and module-level function names declared in the ``_mge`` stub."""
    methods: set[str] = set()
    current_class = ""
    for line in stub_path.read_text(encoding="utf-8").splitlines():
        class_match = re.match(r"class (\w+)", line)
        if class_match:
            current_class = class_match.group(1)
            methods.add(current_class)
            continue
        function_match = re.match(r"def (\w+)", line)
        if function_match:
            current_class = ""
            methods.add(function_match.group(1))
            continue
        def_match = re.match(r"    def (\w+)", line)
        if def_match and current_class:
            methods.add(f"{current_class}.{def_match.group(1)}")
    return methods


def load_ignore_list(ignore_path: Path) -> set[str]:
    """Return function names listed in the allowlist file (``#`` comments)."""
    ignored: set[str] = set()
    if not ignore_path.is_file():
        return ignored
    for line in ignore_path.read_text(encoding="utf-8").splitlines():
        name = line.split("#", 1)[0].strip()
        if name:
            ignored.add(name)
    return ignored


def build_report() -> dict:
    functions = parse_c_functions(HEADER)
    rust_names = read_names(re.compile(r"\bmge_[A-Za-z0-9_]+\b"), RUST_SOURCES)
    csharp_names = read_names(
        re.compile(r'EntryPoint\s*=\s*"(mge_[A-Za-z0-9_]+)"'), CSHARP_SOURCES
    )
    python_methods = parse_python_methods(PYTHON_STUB)
    ignored = load_ignore_list(IGNORE_FILE)

    rows: dict[str, dict[str, bool]] = {}
    for name in functions:
        if name in ignored:
            continue
        rows[name] = {
            "rust": name in rust_names,
            "csharp": name in csharp_names,
            "python": PYTHON_MAP.get(name) in python_methods
            if name in PYTHON_MAP
            else False,
        }

    total = len(rows)
    coverage = {
        binding: round(
            100.0 * sum(1 for row in rows.values() if row[binding]) / total, 1
        )
        if total
        else 100.0
        for binding in BINDINGS
    }
    return {
        "total": total,
        "ignored": sorted(ignored),
        "functions": rows,
        "coverage": coverage,
    }


def print_markdown(report: dict) -> None:
    print("| Function | Rust | C# | Python |")
    print("| :--- | :---: | :---: | :---: |")
    for name, row in report["functions"].items():
        cells = ["✅" if row[binding] else "❌" for binding in BINDINGS]
        print(f"| `{name}` | {' | '.join(cells)} |")
    print()
    for binding in BINDINGS:
        covered = sum(1 for row in report["functions"].values() if row[binding])
        print(
            f"- {binding}: {covered}/{report['total']} "
            f"({report['coverage'][binding]:.1f}%)"
        )
    if report["ignored"]:
        print(
            f"- ignored (intentionally C-only): "
            f"{', '.join(f'`{name}`' for name in report['ignored'])}"
        )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="print JSON summary")
    parser.add_argument(
        "--fail-under",
        type=float,
        default=None,
        metavar="PERCENT",
        help="exit 1 when any binding's coverage is below PERCENT",
    )
    parser.add_argument(
        "--binding",
        action="append",
        choices=BINDINGS,
        default=None,
        help="limit --fail-under to this binding (repeatable; default: all)",
    )
    args = parser.parse_args(argv)

    report = build_report()
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print_markdown(report)

    if args.fail_under is not None:
        below = [
            binding
            for binding in (args.binding or BINDINGS)
            if report["coverage"][binding] < args.fail_under
        ]
        if below:
            print(
                f"coverage below {args.fail_under}%: {', '.join(below)}",
                file=sys.stderr,
            )
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
