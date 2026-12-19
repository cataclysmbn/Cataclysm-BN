set(MAIN_CPP ${CMAKE_SOURCE_DIR}/src/main.cpp)
set(MESSAGES_CPP ${CMAKE_SOURCE_DIR}/src/messages.cpp)
set(RESOURCE_RC ${CMAKE_SOURCE_DIR}/src/resource.rc)

if (WIN32)
    set(RSRC_RC_DEP "${CMAKE_SOURCE_DIR}/data/cataicon.ico")
    set(RSRC_RC_DEP "${RSRC_RC_DEP};${CMAKE_SOURCE_DIR}/data/application_manifest.xml")
    set_source_files_properties(
            ${RESOURCE_RC}
            PROPERTIES
            OBJECT_DEPENDS "${RSRC_RC_DEP}")
endif ()

if (DEFINED ENV{GITHUB_RUN_ID})
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/crash.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
        "CATA_CI_BUILD=\"$ENV{GITHUB_RUN_ID}-$ENV{GITHUB_RUN_ATTEMPT}\"")
endif ()

file(GLOB_RECURSE CATACLYSM_BN_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
list(FILTER CATACLYSM_BN_SOURCES EXCLUDE REGEX "/src/(lua|sol|third-party)/")

list(REMOVE_ITEM CATACLYSM_BN_SOURCES ${MAIN_CPP} ${MESSAGES_CPP})

# Lua binding translation units are template-heavy and primarily run at startup;
# compile them with no optimization to reduce build times.
file(GLOB CATALUA_BINDINGS_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/catalua_bindings*.cpp)
if (MSVC)
    set(CATALUA_BINDINGS_COMPILE_OPTIONS /Od /Ob0)
else ()
    set(CATALUA_BINDINGS_COMPILE_OPTIONS -O0 -g0)
    if (BACKTRACE AND DEFINED ENV{GITHUB_RUN_ID})
        set(CATALUA_BINDINGS_COMPILE_OPTIONS -O0 -g1)
    endif ()
endif ()
foreach (catalua_src IN LISTS CATALUA_BINDINGS_SOURCES)
    set_source_files_properties(${catalua_src} PROPERTIES
        COMPILE_OPTIONS "${CATALUA_BINDINGS_COMPILE_OPTIONS}"
        SKIP_PRECOMPILE_HEADERS ON)
endforeach ()

file(GLOB_RECURSE CATACLYSM_BN_HEADERS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.h)
list(FILTER CATACLYSM_BN_HEADERS EXCLUDE REGEX "/src/(lua|sol|third-party)/")

add_subdirectory(lua)
if (UNIX)
    target_compile_definitions(liblua PUBLIC LUA_USE_LINUX)
elseif (APPLE)
    target_compile_definitions(liblua PUBLIC LUA_USE_MACOSX)
elseif (WIN32)
    target_compile_definitions(liblua PUBLIC LUA_USE_WINDOWS)
endif()

add_subdirectory(sol)

# Get GIT version strings
add_custom_target(
    get_version
    DEPENDS ${CMAKE_SOURCE_DIR}/src/version.h
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

add_custom_command(
    OUTPUT ${CMAKE_SOURCE_DIR}/src/version.h
    COMMAND ${CMAKE_COMMAND}
            -D SRC=${CMAKE_SOURCE_DIR}/src/version.h.in
            -D DST=${CMAKE_SOURCE_DIR}/src/version.h
            -D GIT_EXECUTABLE=${GIT_EXECUTABLE}
            -P ${CMAKE_SOURCE_DIR}/src/version.cmake
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# Function to setup common properties for both tiles and curses targets
function(setup_common_target_properties target_name)
    # Add version dependency
    add_dependencies(${target_name} get_version)

    # Add common libraries
    target_link_libraries(${target_name} PUBLIC ZLIB::ZLIB)
    target_link_libraries(${target_name} PUBLIC SQLite3::SQLite3)

    # Setup threading
    if (CMAKE_USE_PTHREADS_INIT)
        target_compile_options(${target_name} PUBLIC "-pthread")
    endif ()

    if (CMAKE_THREAD_LIBS_INIT)
        target_link_libraries(${target_name} PUBLIC ${CMAKE_THREAD_LIBS_INIT})
    endif ()

    target_compile_definitions(${target_name} PUBLIC LUA)
    if (UNIX)
        target_compile_definitions(${target_name} PUBLIC LUA_USE_LINUX)
    elseif (APPLE)
        target_compile_definitions(${target_name} PUBLIC LUA_USE_MACOSX)
    endif()
    target_link_libraries(${target_name} PUBLIC libsol)

    # Windows-specific libraries
    if (WIN32)
        target_link_libraries(${target_name} PUBLIC gdi32.lib)
        target_link_libraries(${target_name} PUBLIC winmm.lib)
        target_link_libraries(${target_name} PUBLIC imm32.lib)
        target_link_libraries(${target_name} PUBLIC ole32.lib)
        target_link_libraries(${target_name} PUBLIC oleaut32.lib)
        target_link_libraries(${target_name} PUBLIC version.lib)

        if (BACKTRACE)
            target_link_libraries(${target_name} PUBLIC dbghelp.lib)
            if (LIBBACKTRACE)
                target_link_libraries(${target_name} PUBLIC backtrace)
            endif ()
        endif ()
    elseif (APPLE)
        target_link_libraries(${target_name} PUBLIC "-framework CoreFoundation")
    endif ()

    # Backtrace support
    if (BACKTRACE AND CMAKE_DL_LIBS)
        target_link_libraries(${target_name} PUBLIC ${CMAKE_DL_LIBS})
    endif ()
    if (LIBBACKTRACE)
        target_link_libraries(${target_name} PUBLIC backtrace)
    endif ()

    # Tracy profiling support
    if (USE_TRACY)
        target_link_libraries(${target_name} PUBLIC TracyClient)
        target_include_directories(${target_name} SYSTEM PUBLIC ${tracy_SOURCE_DIR}/public)
        target_compile_definitions(${target_name} PUBLIC USE_TRACY)
    endif ()
endfunction()

function(link_sdl_core target_name)
    if (NOT DYNAMIC_LINKING)
        target_link_libraries(${target_name} PUBLIC SDL3::SDL3-static)
    else()
        target_link_libraries(${target_name} PUBLIC SDL3::SDL3)
    endif ()
    target_compile_definitions(${target_name} PUBLIC CATA_SDL)
endfunction()

function(link_sdl_mixer target_name)
    if (NOT DYNAMIC_LINKING)
        target_link_libraries(${target_name} PUBLIC SDL3_mixer::SDL3_mixer-static)
    else()
        target_link_libraries(${target_name} PUBLIC SDL3_mixer::SDL3_mixer)
    endif ()
    target_compile_definitions(${target_name} PUBLIC SDL_SOUND)
endfunction()

# Split sources into ones that check TILES, DYNAMIC_ATLAS or SDL_SOUND and ones that compile the same for every build.
function(cata_split_frontend_sources sources frontend_var shared_var)
    set(frontend)
    set(shared)
    foreach (source IN LISTS sources)
        file(STRINGS ${source} checks LIMIT_COUNT 1
            REGEX "^[ \t]*#[ \t]*(if|ifdef|ifndef|elif).*(TILES|DYNAMIC_ATLAS|SDL_SOUND)")
        if (checks)
            list(APPEND frontend ${source})
        else ()
            list(APPEND shared ${source})
        endif ()
    endforeach ()
    set(${frontend_var} ${frontend} PARENT_SCOPE)
    set(${shared_var} ${shared} PARENT_SCOPE)
endfunction()

# Fail the build when a shared source sees TILES, DYNAMIC_ATLAS or SDL_SOUND.
function(cata_guard_shared_sources target_name)
    if (NOT MSVC)
        target_compile_options(${target_name} PRIVATE
            "SHELL:-include \"${CMAKE_SOURCE_DIR}/build-scripts/shared_source_guard.h\"")
    endif ()
endfunction()

cata_split_frontend_sources("${CATACLYSM_BN_SOURCES}" CATACLYSM_BN_FRONTEND_SOURCES CATACLYSM_BN_SHARED_SOURCES)

# Sources that compile the same for tiles and curses build once for both.
if (TILES OR CURSES)
    add_library(cataclysm-bn-game OBJECT
            ${CATACLYSM_BN_SHARED_SOURCES}
            ${CATACLYSM_BN_HEADERS})
    target_include_directories(cataclysm-bn-game PUBLIC ${CMAKE_SOURCE_DIR}/src)
    setup_common_target_properties(cataclysm-bn-game)
    cata_guard_shared_sources(cataclysm-bn-game)
    if (CATA_SDL)
        link_sdl_core(cataclysm-bn-game)
    endif ()
    if (CATA_SHADERS)
        add_dependencies(cataclysm-bn-game cata_shaders)
    endif ()
endif ()

# Build tiles version if requested
if (TILES)
    add_library(
            cataclysm-bn-tiles-common OBJECT
            ${CATACLYSM_BN_FRONTEND_SOURCES})
    target_link_libraries(cataclysm-bn-tiles-common PUBLIC cataclysm-bn-game)

    if (WIN32)
        add_executable(
                cataclysm-bn-tiles WIN32
                ${MAIN_CPP}
                ${MESSAGES_CPP}
                ${RESOURCE_RC})
        if (MSVC)
            # Use only our RT_MANIFEST from resource.rc
            target_link_options(cataclysm-bn-tiles PRIVATE "LINKER:/MANIFEST:NO")
        endif ()
        target_compile_definitions(cataclysm-bn-tiles PRIVATE USE_WINMAIN)
    else ()
        add_executable(cataclysm-bn-tiles
                ${MAIN_CPP}
                ${MESSAGES_CPP})
    endif ()

    setup_common_target_properties(cataclysm-bn-tiles-common)

    # Tiles-specific setup
    target_compile_definitions(cataclysm-bn-tiles-common PUBLIC TILES)
    link_sdl_core(cataclysm-bn-tiles-common)
    if (DYNAMIC_ATLAS)
        target_compile_definitions(cataclysm-bn-tiles-common PUBLIC DYNAMIC_ATLAS)
    endif()
    target_link_libraries(cataclysm-bn-tiles PRIVATE cataclysm-bn-tiles-common cataclysm-bn-game)

    # Windows specific tiles libraries
    if (WIN32)
        target_link_libraries(cataclysm-bn-tiles-common PUBLIC setupapi.lib)
        if (SOUND)
            target_link_libraries(cataclysm-bn-tiles-common PUBLIC shlwapi.lib)
        endif()
    endif()

    if (NOT DYNAMIC_LINKING)
        target_link_libraries(cataclysm-bn-tiles-common PUBLIC
            SDL3_image::SDL3_image-static
            SDL3_ttf::SDL3_ttf-static
        )
    else()
        target_link_libraries(cataclysm-bn-tiles-common PUBLIC
            SDL3_image::SDL3_image
            SDL3_ttf::SDL3_ttf
        )
    endif ()

    if (SOUND)
        link_sdl_mixer(cataclysm-bn-tiles-common)
    endif ()

    if (RELEASE)
        install(TARGETS cataclysm-bn-tiles RUNTIME)
    endif ()

    set_target_properties(cataclysm-bn-tiles PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    if (COMMAND cata_copy_windows_lavapipe_runtime)
        cata_copy_windows_lavapipe_runtime(cataclysm-bn-tiles)
    endif()

    if( LUA_DOCS_ON_BUILD AND NOT CMAKE_CROSSCOMPILING )
        set(CATA_EXE_ENV ${CMAKE_COMMAND} -E env --unset=LD_LIBRARY_PATH $<TARGET_FILE:cataclysm-bn-tiles>)
        add_custom_command(
            TARGET cataclysm-bn-tiles POST_BUILD
            COMMAND ${CATA_EXE_ENV} --cli-doc docs/en/dev/reference/cli_options.md
            COMMAND ${CATA_EXE_ENV} --lua-doc docs/en/mod/lua/reference/lua.md --lua-types lua_annotations.lua
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            COMMENT "Generating CLI and Lua reference docs"
            VERBATIM
        )
    endif()

    if (CATA_SHADERS)
        add_dependencies(cataclysm-bn-tiles-common cata_shaders)
    endif ()
endif ()

# Build curses version if requested
if (CURSES)
    add_library(cataclysm-bn-common OBJECT
            ${CATACLYSM_BN_FRONTEND_SOURCES})
    target_link_libraries(cataclysm-bn-common PUBLIC cataclysm-bn-game)

    if (WIN32)
        add_executable(cataclysm-bn
                ${MAIN_CPP}
                ${MESSAGES_CPP}
                ${RESOURCE_RC})
        if (MSVC)
            # Use only our RT_MANIFEST from resource.rc
            target_link_options(cataclysm-bn PRIVATE "LINKER:/MANIFEST:NO")
        endif ()
    else ()
        add_executable(cataclysm-bn
                ${MAIN_CPP}
                ${MESSAGES_CPP})
    endif ()

    setup_common_target_properties(cataclysm-bn-common)

    # Curses-specific setup
    target_include_directories(cataclysm-bn-common PUBLIC ${CURSES_INCLUDE_DIR})
    target_link_libraries(cataclysm-bn-common PUBLIC ${CURSES_LIBRARIES})
    if (CATA_SDL)
        link_sdl_core(cataclysm-bn-common)
    endif()
    if (SOUND)
        link_sdl_mixer(cataclysm-bn-common)
    endif()
    target_link_libraries(cataclysm-bn PRIVATE cataclysm-bn-common cataclysm-bn-game)

    if (CATA_SHADERS)
        add_dependencies(cataclysm-bn-common cata_shaders)
    endif ()

    if (RELEASE)
        install(TARGETS cataclysm-bn RUNTIME)
    endif ()
    if (COMMAND cata_copy_windows_lavapipe_runtime)
        cata_copy_windows_lavapipe_runtime(cataclysm-bn)
    endif()
endif ()
