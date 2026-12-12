if (BUILD_TESTING AND (TILES OR CURSES))
    file(GLOB CATACLYSM_BN_TEST_SOURCES CONFIGURE_DEPENDS
            ${CMAKE_SOURCE_DIR}/tests/*.cpp)

    # Enabling benchmarks
    add_definitions(-DCATCH_CONFIG_ENABLE_BENCHMARKING)

    # TODO: build MO files required for tests

    # This needs to include catch.h with different macro switch
    set_source_files_properties(test_main.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    # Catch2 v2 uses __COUNTER__, which Clang 22 reports under -Wpedantic.
    set(CATCH2_COMPILE_OPTIONS $<$<CXX_COMPILER_ID:Clang>:-Wno-c2y-extensions>)

    cata_split_frontend_sources("${CATACLYSM_BN_TEST_SOURCES}"
        CATACLYSM_BN_TEST_FRONTEND_SOURCES CATACLYSM_BN_TEST_SHARED_SOURCES)

    # Tests that compile the same for tiles and curses build once for both.
    add_library(cata_test-common OBJECT ${CATACLYSM_BN_TEST_SHARED_SOURCES})
    target_link_libraries(cata_test-common PUBLIC cataclysm-bn-game)
    target_compile_options(cata_test-common PRIVATE ${CATCH2_COMPILE_OPTIONS})
    cata_guard_shared_sources(cata_test-common)
    if (NOT "${CMAKE_EXPORT_COMPILE_COMMANDS}")
        target_precompile_headers(cata_test-common PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/pch/tests-pch.hpp)
    endif ()

    if (TILES)
        add_executable(cata_test-tiles ${CATACLYSM_BN_TEST_FRONTEND_SOURCES})
        target_link_libraries(cata_test-tiles PRIVATE
            cataclysm-bn-tiles-common cataclysm-bn-game cata_test-common)
        target_compile_options(cata_test-tiles PRIVATE ${CATCH2_COMPILE_OPTIONS})

        add_test(
            NAME test-tiles
            COMMAND sh -c "$<TARGET_FILE:cata_test-tiles> --rng-seed time"
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

        set_target_properties( cata_test-tiles PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" )
        if (MSVC AND CATA_MSVC_FAST_LINK)
            # CI runs the tests on other runners without the object files that a FASTLINK PDB needs for backtraces.
            target_link_options(cata_test-tiles PRIVATE /DEBUG:FULL)
        endif ()
        if (COMMAND cata_copy_windows_lavapipe_runtime)
            cata_copy_windows_lavapipe_runtime(cata_test-tiles)
        endif()
    endif ()

    if (CURSES)
        add_executable(cata_test ${CATACLYSM_BN_TEST_FRONTEND_SOURCES})
        target_link_libraries(cata_test PRIVATE cataclysm-bn-common cataclysm-bn-game cata_test-common)
        target_compile_options(cata_test PRIVATE ${CATCH2_COMPILE_OPTIONS})

        add_test(
            NAME test
            COMMAND sh -c "$<TARGET_FILE:cata_test> --rng-seed time"
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

        if (COMMAND cata_copy_windows_lavapipe_runtime)
            cata_copy_windows_lavapipe_runtime(cata_test)
        endif()
    endif ()
endif ()
