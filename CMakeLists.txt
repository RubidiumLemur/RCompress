cmake_minimum_required(VERSION 3.16)
project(RCompress VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Static by default.  A shared build needs PVRTC_SHARED in every consumer;
# the library target defines it for its own interface automatically.
option(BUILD_SHARED_LIBS "Build libpvrtc as a shared library" OFF)
option(PVRTC_BUILD_CLI "Build the pvrtc command line tool" ON)
# The unit tests and CLI smoke test are part of the maintainer's development
# harness.  When they are absent (a library-only source drop), the option
# defaults off so a plain configure still succeeds.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_codec.c")
    set(PVRTC_TESTS_PRESENT ON)
else()
    set(PVRTC_TESTS_PRESENT OFF)
endif()
option(PVRTC_BUILD_TESTS "Build the unit tests and CLI smoke tests"
       ${PVRTC_TESTS_PRESENT})
option(PVRTC_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

# The library: encoder, decoder, shared helpers and the PVR v3 container.
add_library(pvrtc
    src/pvrtc_decode.c
    src/pvrtc_encode.c
    src/pvrtc_common.c
    src/pvrtc_pvr.c
)
add_library(pvrtc::pvrtc ALIAS pvrtc)
target_include_directories(pvrtc
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
# libm is a separate library everywhere except Windows, where the CRT
# provides the math functions.
if(NOT MSVC)
    target_link_libraries(pvrtc PUBLIC m)
endif()
if(BUILD_SHARED_LIBS)
    target_compile_definitions(pvrtc
        PUBLIC  PVRTC_SHARED
        PRIVATE PVRTC_BUILD_DLL
    )
endif()
if(MSVC)
    target_compile_options(pvrtc PRIVATE /W4)
else()
    target_compile_options(pvrtc PRIVATE -Wall -Wextra -Wpedantic)
endif()

# The command line tool.
if(PVRTC_BUILD_CLI)
    add_executable(pvrtc_cli
        cli/pvrtc_main.c
        src/pvrtc_image.c
    )
    set_target_properties(pvrtc_cli PROPERTIES OUTPUT_NAME pvrtc)
    target_include_directories(pvrtc_cli PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
    )
    target_link_libraries(pvrtc_cli PRIVATE pvrtc)
    if(MSVC)
        target_compile_options(pvrtc_cli PRIVATE /W4)
    else()
        target_compile_options(pvrtc_cli PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

# Tests.
if(PVRTC_BUILD_TESTS)
    if(NOT PVRTC_TESTS_PRESENT)
        message(FATAL_ERROR
            "PVRTC_BUILD_TESTS=ON requires the development test harness "
            "(tests/test_codec.c), which is not present")
    endif()
    enable_testing()
    add_executable(test_codec tests/test_codec.c)
    target_link_libraries(test_codec PRIVATE pvrtc)
    if(MSVC)
        target_compile_options(test_codec PRIVATE /W4)
    else()
        target_compile_options(test_codec PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME codec COMMAND test_codec)
    if(PVRTC_BUILD_CLI)
        add_test(NAME selftest COMMAND pvrtc_cli selftest)
        add_test(
            NAME cli
            COMMAND ${CMAKE_COMMAND}
                -DPVRTC_EXE=$<TARGET_FILE:pvrtc_cli>
                -DASSETS=${CMAKE_CURRENT_SOURCE_DIR}/tests/assets
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cli_smoke
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_smoke.cmake
        )
        set_tests_properties(cli PROPERTIES TIMEOUT 300)
    endif()
endif()

# Sanitizers: GCC and Clang use -fsanitize, MSVC uses /fsanitize=address.
if(PVRTC_SANITIZE)
    if(MSVC)
        add_compile_options(/fsanitize=address)
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address,undefined)
    else()
        message(FATAL_ERROR "PVRTC_SANITIZE needs MSVC, GCC or Clang")
    endif()
endif()

# Install.
install(TARGETS pvrtc
        EXPORT pvrtcTargets
        RUNTIME DESTINATION bin
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib)
if(PVRTC_BUILD_CLI)
    install(TARGETS pvrtc_cli RUNTIME DESTINATION bin)
endif()
install(DIRECTORY include/ DESTINATION include)
install(FILES
        README.md
        LICENSE
        THIRD_PARTY_NOTICES.md
        CHANGELOG.md
        DESTINATION share/doc/pvrtc)
install(DIRECTORY docs/ DESTINATION share/doc/pvrtc/docs)
install(EXPORT pvrtcTargets
        FILE pvrtcTargets.cmake
        NAMESPACE pvrtc::
        DESTINATION lib/cmake/pvrtc)
include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/pvrtcConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/pvrtcConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/pvrtcConfigVersion.cmake
        DESTINATION lib/cmake/pvrtc)
