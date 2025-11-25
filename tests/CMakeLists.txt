project(CmakeGoogleTestTemplateProject CXX)

add_executable(log_test log_test.cpp)
add_executable(crash_one_server_test crash_one_server_5_test.cpp)
add_executable(crash_two_server_test crash_two_server_5_6_test.cpp)
add_executable(crash_three_server_test crash_three_server_5_6_7_test.cpp)
add_executable(crash_four_server_test crash_four_server_5_6_7_8_test.cpp)

target_link_libraries(log_test
    PUBLIC
    gtest_main
    gmock_main
    pthread
    ClientServer
    HelperLibrary
    TerminalInput
)

target_link_libraries(crash_one_server_test
    PUBLIC
    gtest_main
    gmock_main
    pthread
    ClientServer
    HelperLibrary
    TerminalInput
)

target_link_libraries(crash_two_server_test
    PUBLIC
    gtest_main
    gmock_main
    pthread
    ClientServer
    HelperLibrary
    TerminalInput
)

target_link_libraries(crash_three_server_test
    PUBLIC
    gtest_main
    gmock_main
    pthread
    ClientServer
    HelperLibrary
    TerminalInput
)

target_link_libraries(crash_four_server_test
    PUBLIC
    gtest_main
    gmock_main
    pthread
    ClientServer
    HelperLibrary
    TerminalInput
)

add_test(
    NAME log_test
    COMMAND log_test
)

add_test(
    NAME crash_one_server_test
    COMMAND crash_one_server_test
)

add_test(
    NAME crash_two_server_test
    COMMAND crash_two_server_test
)

add_test(
    NAME crash_three_server_test
    COMMAND crash_three_server_test
)

add_test(
    NAME crash_four_server_test
    COMMAND crash_four_server_test
)