cmake_minimum_required(VERSION 3.27.4)
set(CMAKE_TRY_COMPILE_TARGET_TYPE "STATIC_LIBRARY")
project(CmakeGoogleTestTemplateProject CXX)

# set C++ 17
set (CMAKE_CXX_STANDARD 17)

#get googletest
include(FetchContent)
FetchContent_Declare(
    googletest 
    GIT_REPOSITORY https://github.com/google/googletest
    GIT_TAG v1.14.0
)
# includes sdplog
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG        v1.12.0
)
# populates with specified git repos from FetchContent_Declare
FetchContent_MakeAvailable(googletest spdlog)

option (BUILD_EXAMPLES "Whether or not to build examples"
ON)

option (BUILD_TESTS "Whether or not to build tests"
ON)

SET(GCC_COVERAGE_COMPILE_FLAGS "-ljsoncpp -pthread")
SET(GCC_COVERAGE_LINK_FLAGS    "")

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(JSONCPP jsoncpp)
link_libraries(${JSONCPP_LIBRARIES})

# includes Google's Protobufs
find_package(Protobuf REQUIRED)
include_directories(${Protobuf_INCLUDE_DIRS})
include_directories(${CMAKE_CURRENT_BINARY_DIR})
include_directories(${CMAKE_CURRENT_BINARY_DIR}/messages)

message(STATUS "Adding subdirectories")
add_subdirectory(messages)
add_subdirectory(include)
add_subdirectory(src)

# set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ")
SET(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} ${GCC_COVERAGE_COMPILE_FLAGS}")
SET(CMAKE_EXE_LINKER_FLAGS  "${CMAKE_EXE_LINKER_FLAGS} ${GCC_COVERAGE_LINK_FLAGS}")

if (BUILD_EXAMPLES)
    message(STATUS "Building examples...")
    add_subdirectory(example)
endif()

if (BUILD_TESTS)
    message(STATUS "Building tests...")
    enable_testing()
    add_subdirectory(tests)
endif()