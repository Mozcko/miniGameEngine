# Gameplay building blocks (#505), headless: attributes, abilities, effects, items, quests and a
# strategy toolkit. No SDL or GPU.
add_library(mge_gameplay STATIC
    Abilities.h Abilities.cpp
    AbilityData.h AbilityData.cpp
    Attributes.h Attributes.cpp
    DataReader.h
    FogOfWar.h FogOfWar.cpp
    GameplayReflection.h GameplayReflection.cpp
    GroupOrders.h GroupOrders.cpp
    Inventory.h Inventory.cpp
    InventoryUi.h # Only for those that link mge_ui, too
    ItemData.h ItemData.cpp
    QuestData.h QuestData.cpp
    Quests.h Quests.cpp
    Selection.h Selection.cpp
)
add_library(mge::gameplay ALIAS mge_gameplay)
set_target_properties(mge_gameplay PROPERTIES EXPORT_NAME gameplay)
target_include_directories(mge_gameplay PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_gameplay PUBLIC mge_core)
mge_set_warnings(mge_gameplay)

# For <mge/mge.h>: targets linking this module see MGE_HAS_GAMEPLAY
target_compile_definitions(mge_gameplay INTERFACE MGE_HAS_GAMEPLAY=1)

mge_install_headers(gameplay
    Abilities.h
    AbilityData.h
    Attributes.h
    FogOfWar.h
    GameplayReflection.h
    GroupOrders.h
    Inventory.h
    InventoryUi.h
    ItemData.h
    QuestData.h
    Quests.h
    Selection.h
)
