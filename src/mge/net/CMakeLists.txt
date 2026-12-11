# Networking (#223, ADR 0011), headless: datagram transports (UDP, deterministic simulator), reliable/unreliable
# connections and client/server sessions. No SDL or GPU.
add_library(mge_net STATIC
    Transport.h Transport.cpp
    NetSimulator.h NetSimulator.cpp
    Connection.h Connection.cpp
    Session.h Session.cpp
    Replication.h Replication.cpp
    Rollback.h Rollback.cpp
    Lobby.h Lobby.cpp
    BitStream.h BitStream.cpp
)
add_library(mge::net ALIAS mge_net)
set_target_properties(mge_net PROPERTIES EXPORT_NAME net)
target_include_directories(mge_net PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_net PUBLIC mge_core)
if(WIN32)
    target_link_libraries(mge_net PRIVATE ws2_32)
endif()
mge_set_warnings(mge_net)

# For <mge/mge.h>: targets linking this module see MGE_HAS_NET
target_compile_definitions(mge_net INTERFACE MGE_HAS_NET=1)

mge_install_headers(net
    Transport.h
    NetSimulator.h
    Connection.h
    Session.h
    Replication.h
    Rollback.h
    Lobby.h
    BitStream.h
)
