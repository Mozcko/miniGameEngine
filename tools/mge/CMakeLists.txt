# Engine command-line tool (mge CLI)

add_library(mge_cli_core STATIC
    Process.h Process.cpp
    Colors.h
    Project.h Project.cpp
    Doctor.h Doctor.cpp
    Inspect.h Inspect.cpp
    Validate.h Validate.cpp
    Snapshot.h Snapshot.cpp
    Commands.h Commands.cpp
    wizard/WizardModel.h wizard/WizardModel.cpp
    wizard/TerminalView.h wizard/TerminalView.cpp
)

target_include_directories(mge_cli_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${miniGameEngine_SOURCE_DIR}/src
    ${miniGameEngine_BINARY_DIR}/generated/include
)

target_compile_definitions(mge_cli_core PUBLIC
    MGE_SOURCE_TEMPLATES_DIR="${miniGameEngine_SOURCE_DIR}/templates"
    $<$<BOOL:${MSVC}>:_CRT_SECURE_NO_WARNINGS>
)

if(MSVC)
    target_compile_options(mge_cli_core PUBLIC /utf-8)
endif()

target_link_libraries(mge_cli_core PUBLIC mge_core mge_physics) # physics: its components for mge validate
target_link_libraries(mge_cli_core PUBLIC mge_core mge_procgen)
mge_set_warnings(mge_cli_core)

add_executable(mge Main.cpp)
target_link_libraries(mge PRIVATE mge_cli_core)
set_target_properties(mge PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
mge_set_warnings(mge)

if(MGE_INSTALL)
    install(TARGETS mge RUNTIME DESTINATION bin)
endif()
