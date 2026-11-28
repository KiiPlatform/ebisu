file(GLOB kii_srcs CONFIGURE_DEPENDS ./*.c)
add_library(ebisu_kii_objs OBJECT ${kii_srcs})
target_include_directories(ebisu_kii_objs
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    # kii's own sources include its private headers by bare name.
    PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>)
target_link_libraries(ebisu_kii_objs
    PRIVATE ebisu_core_objs ebisu_jkii_objs)
# The sizes the root CMakeLists.txt was given, for kii and for everything built
# against it, as they change the layout of its types.
if(EBISU_KII_SIZE_DEFINITIONS)
    target_compile_definitions(ebisu_kii_objs PUBLIC ${EBISU_KII_SIZE_DEFINITIONS})
endif()
ebisu_configure_target(ebisu_kii_objs)

# kii alone: jkii and ebisu_core are libraries of their own, which it links.
# It sends its requests through an ebisu_http_t of the application's, such as
# khc's, and its push task drives an ebisu_mqtt_t of the application's, such as
# kmqtt's, so it links neither.
add_library(kii $<TARGET_OBJECTS:ebisu_kii_objs>)
target_include_directories(kii
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
# kii.h includes jkii.h and ebisu_core's headers.
target_link_libraries(kii PUBLIC jkii ebisu_core)
if(EBISU_KII_SIZE_DEFINITIONS)
    target_compile_definitions(kii PUBLIC ${EBISU_KII_SIZE_DEFINITIONS})
endif()
set_target_properties(kii PROPERTIES
    OUTPUT_NAME ebisu_kii VERSION ${version} SOVERSION ${soversion})
ebisu_configure_target(kii)

install(FILES
    ${CMAKE_CURRENT_SOURCE_DIR}/include/kii.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/kii_task_callback.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS kii EXPORT ebisu-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
