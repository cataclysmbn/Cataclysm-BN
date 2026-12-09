# The JSON reader depends on the value pool layout, the accepted text and the error messages of
# yyjson 0.13.0. yyjson installs no package version file, so read the version of an installed yyjson
# from its header, and use only 0.13.0.
find_file(YYJSON_HEADER yyjson.h)
if (YYJSON_HEADER)
    file(STRINGS "${YYJSON_HEADER}" yyjson_version_line REGEX "^#define YYJSON_VERSION_STRING ")
endif ()
if (yyjson_version_line MATCHES "\"0\\.13\\.0\"")
    find_package(yyjson CONFIG QUIET)
endif ()
if (yyjson_FOUND)
    # The game and the tests link yyjson from different directories.
    set_target_properties(yyjson::yyjson PROPERTIES IMPORTED_GLOBAL TRUE)
else ()
    message(STATUS "Installing yyjson from Source")
    include(FetchContent)
    # Build yyjson static in a function scope: the fetched SDL3 libraries set BUILD_SHARED_LIBS ON.
    function(fetch_yyjson)
        set(BUILD_SHARED_LIBS OFF)
        set(YYJSON_INSTALL OFF)
        FetchContent_Declare(yyjson
            URL https://github.com/ibireme/yyjson/archive/refs/tags/0.13.0.tar.gz
            URL_HASH SHA256=34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae)
        FetchContent_MakeAvailable(yyjson)
        # Include yyjson.h as a system header, so the game's warning flags skip it.
        target_include_directories(yyjson SYSTEM INTERFACE ${yyjson_SOURCE_DIR}/src)
    endfunction()
    fetch_yyjson()
    add_library(yyjson::yyjson ALIAS yyjson)
endif ()
