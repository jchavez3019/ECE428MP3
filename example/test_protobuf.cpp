#include "membershiplist.pb.h"
#include "spdlog/spdlog.h"
#include <cstdio>
#include <string>

using namespace std;

int main (int argc, char **argv) {

    GOOGLE_PROTOBUF_VERIFY_VERSION;

    faultdetection::MemberList test_ml;
    faultdetection::MemberList test_ml_2;
    
    for (int i = 0; i < 10; i++) {
        faultdetection::MemberList_MLEntry* ml_entry = test_ml.add_entries();
        ml_entry->set_vm_port(i+1);
        ml_entry->set_heartbeat(100 + 5*i);
        ml_entry->set_status(true);
    }

    string ser;
    test_ml.SerializeToString(&ser);
    printf("Serialized string holds %ld bytes\n", ser.size());
    test_ml_2.ParseFromString(ser);

    int num_entries = test_ml_2.entries_size();
    printf("After parsing, there are %d entries\n", num_entries);
    for (int i = 0; i < num_entries; i++) {
        faultdetection::MemberList_MLEntry ent = test_ml_2.entries(i);
        printf("Entry: %d | VM: %d, Heartbeat: %d, Running: %d\n", i, ent.vm_port(), ent.heartbeat(), ent.status());
    }

    printf("Test proto successful\nNow testing sdpglog\n");

    spdlog::info("Welcome to spdlog!");
    spdlog::error("Some error message with arg: {}", 1);
    
    spdlog::warn("Easy padding in numbers like {:08d}", 12);
    spdlog::critical("Support for int: {0:d};  hex: {0:x};  oct: {0:o}; bin: {0:b}", 42);
    spdlog::info("Support for floats {:03.2f}", 1.23456);
    spdlog::info("Positional args are {1} {0}..", "too", "supported");
    spdlog::info("{:<30}", "left aligned");
    
    spdlog::set_level(spdlog::level::debug); // Set global log level to debug
    spdlog::debug("This message should be displayed..");    
    
    // change log pattern
    spdlog::set_pattern("[%H:%M:%S %z] [%n] [%^---%L---%$] [thread %t] %v");
    
    // Compile time log levels
    // define SPDLOG_ACTIVE_LEVEL to desired level
    SPDLOG_TRACE("Some trace message with param {}", 42);
    SPDLOG_DEBUG("Some debug message");

    return 0;
}