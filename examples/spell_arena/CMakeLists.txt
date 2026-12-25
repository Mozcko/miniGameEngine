# Spell arena (#514): a mage against waves of monsters, with abilities and effects that come from
# spells.abilities.json. The file is embedded; SPELL_ARENA_DATA=<this folder> reads it, with hot reload.
file(READ spells.abilities.json SPELL_DATA)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS spells.abilities.json)
configure_file(SpellData.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/SpellData.h @ONLY)

add_library(spell_arena_logic STATIC SpellArena.h SpellArena.cpp)
target_link_libraries(spell_arena_logic PUBLIC mge_core mge_gameplay)
target_include_directories(spell_arena_logic PUBLIC ${PROJECT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/generated)
mge_set_warnings(spell_arena_logic)

mge_add_game(spell_arena
    SOURCES SpellArenaApp.cpp
    LIBRARIES spell_arena_logic
    MODULES platform gpu graphics audio ui gameplay
    SMOKE_FRAMES 120)
