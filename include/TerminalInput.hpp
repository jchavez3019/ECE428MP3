#pragma once

#include <stdlib.h>
#include <stdio.h>
#include <string>
#include <jsoncpp/json/json.h>
#include <fstream>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string>
#include <cstring>


using namespace std;

int printLocalGrep(string grepCmd, int this_machine_no, FILE* save_file, bool display=true);

int printOtherVMOutputs(int machine_no, FILE* save_file, bool display = true);

int sendGrepToClient(int newSocket, int this_machine_no, bool display = false);

int sendGrepFromClientToServer(int client_fd, string grep_cmd);

int clientReadFromServer(int client_fd,int client_no);
