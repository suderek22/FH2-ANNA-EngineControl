cmake_minimum_required(VERSION 3.21)
project(FH2ANNAEngineControl VERSION 0.7.4 LANGUAGES CXX)

include(CTest)
add_library(engine_control_policy INTERFACE)
target_include_directories(engine_control_policy INTERFACE src)
target_compile_features(engine_control_policy INTERFACE cxx_std_17)

if(BUILD_TESTING)
    add_executable(engine_control_test tests/policy.cpp)
    target_link_libraries(engine_control_test PRIVATE engine_control_policy)
    add_test(NAME engine_control_policy COMMAND engine_control_test)

    add_executable(engine_control_trace_test tests/shift_trace.cpp)
    target_link_libraries(engine_control_trace_test PRIVATE engine_control_policy)
    add_test(NAME engine_control_shift_trace COMMAND engine_control_trace_test)

    add_executable(engine_control_ignition_test tests/ignition_timing.cpp)
    target_link_libraries(engine_control_ignition_test PRIVATE engine_control_policy)
    add_test(NAME engine_control_ignition_timing COMMAND engine_control_ignition_test)

    add_executable(engine_control_starter_test tests/starter_profile.cpp)
    target_link_libraries(engine_control_starter_test PRIVATE engine_control_policy)
    add_test(NAME engine_control_starter_profile COMMAND engine_control_starter_test)

    add_executable(engine_control_hud_test tests/cruise_hud_layout.cpp)
    target_link_libraries(engine_control_hud_test PRIVATE engine_control_policy)
    add_test(NAME engine_control_hud_layout COMMAND engine_control_hud_test)

    add_executable(engine_control_shared_lb_test tests/shared_lb.cpp)
    target_link_libraries(engine_control_shared_lb_test PRIVATE engine_control_policy)
    add_test(NAME engine_control_shared_lb COMMAND engine_control_shared_lb_test)
endif()

option(BUILD_FH2_ADDON "Build the Windows x64 add-on" ${WIN32})
if(BUILD_FH2_ADDON)
    if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The add-on requires a Windows x64 toolchain")
    endif()

    include(FetchContent)
    FetchContent_Declare(fh2_anna
        GIT_REPOSITORY https://github.com/qiangqiang101/FH2-ANNA.git
        GIT_TAG bd1f48842a6704b6089e1f92d0056f97ed82866e
        GIT_SUBMODULES platform
        SOURCE_SUBDIR sdk_headers_only
    )
    FetchContent_MakeAvailable(fh2_anna)

    if(BUILD_TESTING)
        target_sources(engine_control_hud_test PRIVATE "${fh2_anna_SOURCE_DIR}/platform/src/strings.cpp")
        target_include_directories(engine_control_hud_test PRIVATE "${fh2_anna_SOURCE_DIR}/platform/src")
        target_compile_definitions(engine_control_hud_test PRIVATE FH2_HUD_ZIP_TEST)
        target_sources(engine_control_hud_test PRIVATE src/nitro_hud.cpp)
        target_compile_definitions(engine_control_hud_test PRIVATE FH2_NITRO_HUD_TEST)
        add_executable(engine_control_nitro_import_test tests/nitro_import.cpp src/nitro_compat.cpp)
        target_link_libraries(engine_control_nitro_import_test PRIVATE engine_control_policy)
        target_include_directories(engine_control_nitro_import_test PRIVATE "${fh2_anna_SOURCE_DIR}/platform/include")
        target_compile_definitions(engine_control_nitro_import_test PRIVATE FH2_NITRO_COMPAT_TEST)
        add_test(NAME engine_control_nitro_import COMMAND engine_control_nitro_import_test)
        add_executable(engine_control_hud_register_test tests/cruise_hud_register.cpp src/cruise_hud.cpp src/nitro_hud.cpp "${fh2_anna_SOURCE_DIR}/platform/src/strings.cpp")
        target_link_libraries(engine_control_hud_register_test PRIVATE engine_control_policy)
        target_include_directories(engine_control_hud_register_test PRIVATE "${fh2_anna_SOURCE_DIR}/platform/include" "${fh2_anna_SOURCE_DIR}/platform/src")
        if(MINGW)
            target_compile_options(engine_control_hud_register_test PRIVATE -fms-extensions)
        endif()
        add_test(NAME engine_control_hud_register COMMAND engine_control_hud_register_test)
    endif()

    enable_language(RC)
    set(FH2_STARTER_LIBRARY "" CACHE PATH "Local starter library to embed in the DLL")
    set(starter_resources "")
    set(starter_inputs "")
    if(FH2_STARTER_LIBRARY)
        include(cmake/StarterResources.cmake)
    endif()
    configure_file(src/version.rc.in version.rc @ONLY)
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/version.rc" APPEND PROPERTY OBJECT_DEPENDS "${starter_inputs}")
    add_library(FH2ANNAEngineControl MODULE src/mod.cpp src/car_probe.cpp src/cruise_hud.cpp src/native_cruise.cpp src/native_radio.cpp src/parking_sensors.cpp src/native_ignition.cpp src/native_shift.cpp src/nitro_compat.cpp src/nitro_hud.cpp src/settings.cpp src/startup_audio.cpp "${fh2_anna_SOURCE_DIR}/platform/src/strings.cpp" "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
    target_include_directories(FH2ANNAEngineControl PRIVATE
        "${fh2_anna_SOURCE_DIR}/include" "${fh2_anna_SOURCE_DIR}/platform/include" "${fh2_anna_SOURCE_DIR}/platform/src")
    target_compile_definitions(FH2ANNAEngineControl PRIVATE ENGINE_CONTROL_VERSION="${PROJECT_VERSION}")
    target_link_libraries(FH2ANNAEngineControl PRIVATE engine_control_policy winmm)
    set_target_properties(FH2ANNAEngineControl PROPERTIES PREFIX ""
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    if(MINGW)
        target_compile_options(FH2ANNAEngineControl PRIVATE -fms-extensions)
        target_link_options(FH2ANNAEngineControl PRIVATE -static)
    endif()
    install(TARGETS FH2ANNAEngineControl RUNTIME DESTINATION fh2-mods LIBRARY DESTINATION fh2-mods)
endif()
