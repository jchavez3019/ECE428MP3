#pragma once

#include <string>
#include <vector>
#include <tuple>
#include <netinet/in.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netdb.h>
#include <iostream>
#include <chrono>
#include <fstream>
#include "TerminalInput.hpp"
#include "HelperLibrary.hpp"

using namespace std;
using namespace chrono;
class ClientServer{
    
    VMConfigSettings_t _vm_configs;
    int _clientServerNo;

    static int successNum;

    int _this_machine_no;
    int _num_machines;

public:

    ClientServer(VMConfigSettings_t vm_obj);

    ~ClientServer();

    int queryVMs(string grep_cmd, bool display = true);

private:

    void _clean_up();

};