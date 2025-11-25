project(CmakeGoogleTestTemplateProject CXX)

add_executable(main_mp1 main_mp1.cpp)
add_executable(fork_example fork_example.cpp)
add_executable(thread_pool_example thread_pool_example.cpp)
add_executable(host_server_example HostServer_example.cpp)
add_executable(test_proto test_protobuf.cpp)
add_executable(main_mp2_example main_mp2_example.cpp)
add_executable(main_mp3_example main_mp3_example.cpp)
add_executable(tcpdump_example tcpdump_example.cpp)


# udp tests 
add_executable(receive_udp receive_udp.cpp)
add_executable(send_udp send_udp.cpp)

target_link_libraries(main_mp1
    PUBLIC
    HostServer
    ClientServer
    TerminalInput
    HelperLibrary
)

target_link_libraries(host_server_example
    PUBLIC
    HostServer
    TerminalInput
    HelperLibrary
)

target_link_libraries(test_proto 
    PUBLIC 
    ${Protobuf_LIBRARIES}
    messages
    spdlog::spdlog
)

target_link_libraries(thread_pool_example
    PUBLIC
    ThreadPoolClass
)

target_link_libraries(receive_udp
    PUBLIC
    ${Protobuf_LIBRARIES}
    messages
)

target_link_libraries(send_udp
    PUBLIC
    ${Protobuf_LIBRARIES}
    messages
)

target_link_libraries(main_mp2_example
    PUBLIC
    HelperLibrary
    FailureDetectionServiceLibrary
)

target_link_libraries(main_mp3_example
    PUBLIC
    HelperLibrary
    SDFSClass
)

