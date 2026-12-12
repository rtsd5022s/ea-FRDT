cmake_minimum_required(VERSION 3.20)
project(ea_FRDT VERSION 1.0.6 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# GCC / Clang only. MSVC and the windows-msvc LLVM target are refused in the sources.
if(MSVC)
    message(FATAL_ERROR "ea-FRDT is C23 and supports GNU-compatible compilers only (GCC or Clang).")
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

set(EAFRDT_CORE_SOURCES
    src/fw_num.c
    src/fw_str.c
    src/fw_globals.c
    src/fw_bin.c
    src/fw_dec.c
    src/fw_dpd.c
    src/fw_fmt.c
    src/fw_walk.c
    src/fw_dump.c
    src/fw_cui.c
    src/fw_plat.c
)

add_executable(ea-FRDT src/main.c ${EAFRDT_CORE_SOURCES})
target_include_directories(ea-FRDT PRIVATE include)
target_compile_definitions(ea-FRDT PRIVATE FW_CC_NAME="${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}")

find_package(Threads REQUIRED)

# libm is a separate library on Linux (GLIBC); MSYS2 routes pow/floor/log10
# through msvcrt, so linking "m" there is unnecessary.
if(UNIX)
    set(EAFRDT_MATH_LIB m)
else()
    set(EAFRDT_MATH_LIB "")
endif()

target_link_libraries(ea-FRDT PRIVATE Threads::Threads ${EAFRDT_MATH_LIB})

if(WIN32)
    target_link_libraries(ea-FRDT PRIVATE winmm)
endif()

if(MINGW)
    target_link_options(ea-FRDT PRIVATE -static -static-libgcc)
endif()

# ---------------------------------------------------------------------------
# Optional shared core: libeafrdt.dll + a small DLL-linked host executable.
# ---------------------------------------------------------------------------
option(EAFRDT_BUILD_SHARED "Build libeafrdt.dll and DLL-linked host/test" ON)

if(EAFRDT_BUILD_SHARED)
    add_library(eafrdt SHARED libeafrdt/c_api.c ${EAFRDT_CORE_SOURCES})
    add_library(eafrdt::eafrdt ALIAS eafrdt)

    target_include_directories(eafrdt
        PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libeafrdt>
                $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_compile_features(eafrdt PUBLIC c_std_23)
    target_compile_definitions(eafrdt PRIVATE EAFRDT_BUILD_DLL)
    target_link_libraries(eafrdt PRIVATE Threads::Threads ${EAFRDT_MATH_LIB})
    if(WIN32)
        target_link_libraries(eafrdt PRIVATE winmm)
    endif()

    # Windows keeps the documented "libeafrdt.dll" / "liblibeafrdt.dll.a" pair.
    # Everywhere else use the platform default prefix, so the shared object is
    # libeafrdt.so and a plain "-leafrdt" finds it.
    if(WIN32)
        set_target_properties(eafrdt PROPERTIES OUTPUT_NAME "libeafrdt" PREFIX "")
        set(EAFRDT_PC_LIBNAME "libeafrdt")
        set(EAFRDT_PC_PRIVATE "-lwinmm")
    else()
        set_target_properties(eafrdt PROPERTIES OUTPUT_NAME "eafrdt")
        set(EAFRDT_PC_LIBNAME "eafrdt")
        set(EAFRDT_PC_PRIVATE "-lm -pthread")
    endif()
    set_target_properties(eafrdt PROPERTIES
        C_VISIBILITY_PRESET hidden
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
    )

    if(MINGW)
        target_link_options(eafrdt PRIVATE -static)
    endif()

    add_executable(eafrdt-cli libeafrdt/cli_main.c)
    target_link_libraries(eafrdt-cli PRIVATE eafrdt)
    target_compile_definitions(eafrdt-cli PRIVATE EAFRDT_USE_DLL)
    if(MINGW)
        target_link_options(eafrdt-cli PRIVATE -static)
    endif()

    add_executable(test_capi libeafrdt/test_capi.c)
    target_link_libraries(test_capi PRIVATE eafrdt)
    target_compile_definitions(test_capi PRIVATE EAFRDT_USE_DLL)
    if(MINGW)
        target_link_options(test_capi PRIVATE -static)
    endif()

    # In-tree consumer example (also builds standalone against an installed prefix).
    add_executable(eafrdt-consumer examples/consumer.c)
    target_link_libraries(eafrdt-consumer PRIVATE eafrdt)
    target_compile_definitions(eafrdt-consumer PRIVATE EAFRDT_USE_DLL)
    if(MINGW)
        target_link_options(eafrdt-consumer PRIVATE -static)
    endif()

    # -----------------------------------------------------------------------
    # Install + package export: consumers use find_package(eafrdt) and link
    # eafrdt::eafrdt, or use the generated eafrdt.pc with pkg-config.
    # -----------------------------------------------------------------------
    install(TARGETS eafrdt eafrdt-cli eafrdt-consumer
        EXPORT eafrdtTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )
    install(TARGETS ea-FRDT RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES libeafrdt/c_api.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

    install(EXPORT eafrdtTargets
        NAMESPACE eafrdt::
        FILE eafrdtTargets.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/eafrdt
    )

    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/eafrdtConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/eafrdtConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/eafrdt
    )
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/eafrdtConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/eafrdtConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/eafrdtConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/eafrdt
    )

    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/eafrdt.pc.in
        ${CMAKE_CURRENT_BINARY_DIR}/eafrdt.pc
        @ONLY
    )
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/eafrdt.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
    )
endif()
