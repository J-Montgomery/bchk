cmake_minimum_required(VERSION 3.25)

project(
    bchk
    VERSION 0.1.0
    LANGUAGES C CXX
)

option(BCHK_BUILD_TOOL "Build the bchk CLI and bchk-core library" ON)

## User-facing annotations header
add_library(bchk_headers INTERFACE)
target_sources(bchk_headers
    INTERFACE
        FILE_SET HEADERS
        BASE_DIRS headers
        FILES
            headers/borrowck.h
)

install(TARGETS bchk_headers
    FILE_SET HEADERS DESTINATION include
)

if(BCHK_BUILD_TOOL)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build Type" FORCE)
endif()

## Clang
find_package(LLVM REQUIRED CONFIG)
find_package(Clang REQUIRED CONFIG)

find_library(LIBCLANG_CPP clang-cpp HINTS ${LLVM_LIBRARY_DIRS})
find_library(LIBLLVM_SHARED LLVM-${LLVM_VERSION_MAJOR} HINTS ${LLVM_LIBRARY_DIRS})

add_definitions(${LLVM_DEFINITIONS})
include_directories(${LLVM_INCLUDE_DIRS} ${CLANG_INCLUDE_DIRS})

## Dartfrog
find_package(dartfrog REQUIRED)

## Linter

find_program(CLANG_TIDY NAMES clang-tidy)

if(CLANG_TIDY)
    set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY};--fix;--fix-errors")
endif()


## Formatter

find_program(CLANG_FORMAT NAMES clang-format)

### This would ideally use get_target_property() over the targets, but that feels
### more fragile to me
file(GLOB_RECURSE ALL_SOURCE_FILES
    CONFIGURE_DEPENDS
    "src/*.cpp"
    "src/*.hpp"
    "headers/*.h"
    "test/*.cpp"
    "test/*.hpp"
)

if(CLANG_FORMAT)
    add_custom_target(format
        COMMAND ${CLANG_FORMAT} -i ${ALL_SOURCE_FILES}
        COMMENT "Formatting..."
        VERBATIM)
else()
    message(STATUS "clang-format not found. Disabling format target")
endif()

## BCHK core
add_library(bchk_core
                        src/extractor.cpp
                        src/interface.cpp
                        src/fact_loader.cpp
                        src/error_rules.cpp
                        src/subset_rules.cpp
)

target_include_directories(bchk_core PUBLIC src)
target_include_directories(bchk_core SYSTEM PUBLIC
                                     ${dartfrog_INCLUDE_DIRS}
                                     ${LLVM_INCLUDE_DIRS}
                                     ${CLANG_INCLUDE_DIRS})
target_compile_definitions(bchk_core PRIVATE ${LLVM_DEFINITIONS}
                           BCHK_INCLUDE_HEADER="${CMAKE_CURRENT_SOURCE_DIR}/headers/borrowck.h")

## Build the system summary declaration string main will use for the autoloaded files
set(BCHK_SYSTEM_SUMMARIES
    "${CMAKE_CURRENT_SOURCE_DIR}/summary/std.summaries"
    "${CMAKE_CURRENT_SOURCE_DIR}/summary/cmath.summaries")
list(LENGTH BCHK_SYSTEM_SUMMARIES BCHK_SYSTEM_SUMMARIES_COUNT)
set(BCHK_SYSTEM_SUMMARIES_QUOTED "")
foreach(summary IN LISTS BCHK_SYSTEM_SUMMARIES)
    if(BCHK_SYSTEM_SUMMARIES_QUOTED)
        string(APPEND BCHK_SYSTEM_SUMMARIES_QUOTED ",")
    endif()
    string(APPEND BCHK_SYSTEM_SUMMARIES_QUOTED "\"${summary}\"")
endforeach()

target_compile_options(bchk_core PRIVATE -Wall -Wextra)
target_link_libraries(bchk_core PUBLIC bchk_headers ${LIBCLANG_CPP} ${LIBLLVM_SHARED})

## BCHK main
add_executable(bchk src/main.cpp src/dump.cpp)
target_compile_options(bchk PRIVATE -Wall -Wextra)
target_compile_definitions(bchk PRIVATE
                           BCHK_SYSTEM_SUMMARIES_COUNT=${BCHK_SYSTEM_SUMMARIES_COUNT}
                           "BCHK_SYSTEM_SUMMARIES=${BCHK_SYSTEM_SUMMARIES_QUOTED}")
target_compile_definitions(bchk PRIVATE
                           LLVM_VERSION="${LLVM_VERSION_MAJOR}.${LLVM_VERSION_MINOR}.${LLVM_VERSION_PATCH}"
)
target_link_libraries(bchk PRIVATE bchk_core)

enable_testing()
add_subdirectory(test)

install(TARGETS bchk
    RUNTIME DESTINATION bin
)
install(TARGETS bchk_core
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)
install(FILES ${BCHK_SYSTEM_SUMMARIES} summary/posix.profile
    DESTINATION share/bchk/summary
)

set(CPACK_PACKAGE_NAME "bchk")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_CONTACT "JM")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Borrowchecker for C")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "JM")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= 2.31), libstdc++6 (>= 10), libclang-cpp18, libllvm18")
set(CPACK_GENERATOR "DEB")

include(CPack)

endif() # BCHK_BUILD_TOOL
