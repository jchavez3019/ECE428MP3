#pragma once

#include <netinet/in.h>
#include <arpa/inet.h>
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "TerminalInput.hpp"
#include "HelperLibrary.hpp"

#define DEFAULT_PORT 8080
#define MAX_CONNECTIONS 9 // max connections the server is allowed to handle

using namespace std;

const string DEFAULT_IP_ADDR = "127.0.0.1";

class HostServer {

private:

    struct ChildNode {
        int pid_val;
        ChildNode* next;

        ChildNode(int _pid_val) : pid_val(_pid_val), next(nullptr) {};
    };

    typedef int(*SigCallback_t)(int);

    int _machine_no;
    int _port_no;
    string _ip_addr;
    bool _serverInitialized;
    SigCallback_t _responseCallback;
    ChildNode* _childProcesses;
    
    static HostServer* _uniqueInstance;

public:

    HostServer(string ip_addr, int port_no);

    HostServer(string ip_addr);

    HostServer(int port_no);

    HostServer(VMConfigSettings_t vm_obj);

    HostServer();

    int initServer();

    void displayInfo();

    int setNewResponseCallback(SigCallback_t newResponseCallback);

    ~HostServer();

private:

    int _initServer(string ip_addr, int port_no);

    void _cleanup();

    int static _defaultCallback(int newSocket);

    int _handleRequest(int newSocket);

    void static _catchReturn(int sig_num);

    int _addChildProcess(int childPID);

    int _removeChildProcess(int childPID);

    void _removeAllChildProcesses();

    int _killChildProcesses();

    void static _childReturn(int sig_num);

    void _blockSigChld();

    void _unblockSigChld();

};

