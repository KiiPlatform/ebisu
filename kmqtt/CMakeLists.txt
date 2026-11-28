file(GLOB kmqtt_srcs CONFIGURE_DEPENDS src/*.c)
add_library(ebisu_kmqtt_objs OBJECT ${kmqtt_srcs})
target_include_directories(ebisu_kmqtt_objs
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_link_libraries(ebisu_kmqtt_objs PUBLIC ebisu_core_objs)
ebisu_configure_target(ebisu_kmqtt_objs)

add_library(kmqtt $<TARGET_OBJECTS:ebisu_kmqtt_objs>)
target_include_directories(kmqtt
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
# kmqtt.h includes ebisu_mqtt.h, ebisu_socket.h and ebisu_system.h.
target_link_libraries(kmqtt PUBLIC ebisu_core)
# libebisu_kmqtt, versioned like the others, for the reason given in
# khc/CMakeLists.txt.
set_target_properties(kmqtt PROPERTIES
    OUTPUT_NAME ebisu_kmqtt VERSION ${version} SOVERSION ${soversion})
ebisu_configure_target(kmqtt)

file(GLOB kmqtt_hdrs CONFIGURE_DEPENDS include/*.h)
install(FILES ${kmqtt_hdrs} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS kmqtt EXPORT ebisu-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
