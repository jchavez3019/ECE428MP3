project(CmakeGoogleTestTemplateProject CXX)

add_library(HostServer SHARED HostServer.cpp)
add_library(TerminalInput SHARED TerminalInput.cpp)
add_library(ClientServer SHARED ClientServer.cpp)
add_library(HelperLibrary SHARED HelperLibrary.cpp)
add_library(FailureDetectionServiceLibrary SHARED FailureDetectionService.cpp)
add_library(SDFSClass SHARED sdfs_commands.cpp sdfs_main.cpp sdfs_leadership.cpp sdfs_membership.cpp)
add_library(ThreadPoolClass SHARED ThreadPoolClass.cpp)

target_include_directories(HostServer
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_include_directories(TerminalInput
    PUBLIC
    ${JSONCPP_LIBRARIES}
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_include_directories(ClientServer
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_include_directories(HelperLibrary
    PUBLIC
    ${JSONCPP_LIBRARIES}
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_include_directories(FailureDetectionServiceLibrary
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(FailureDetectionServiceLibrary
    ${Protobuf_LIBRARIES}
    messages
    spdlog::spdlog
)   

target_include_directories(SDFSClass
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(SDFSClass
    ${Protobuf_LIBRARIES}
    messages
    spdlog::spdlog
    ThreadPoolClass
)   

target_include_directories(ThreadPoolClass
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)