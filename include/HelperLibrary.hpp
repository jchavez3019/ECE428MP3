#pragma once

#include<string>
#include <cstring>
#include<vector>
#include<iostream>
#include <netinet/in.h>
#include <netdb.h>
#include <jsoncpp/json/json.h>
#include <stdlib.h>
#include <stdio.h>
#include <fstream>
#include <arpa/inet.h>
#include <unistd.h>
#include <sstream>
#include <math.h>
#include <bits/stdc++.h>


using namespace std;

#define MSS 1024

typedef struct VMConfigSettings
    {
        int my_machine_no;
        int num_machines;
        int introducer_no;
        vector<string> all_ips;
        vector<string> all_host_names;
        vector<int> all_port_no;
        double t_gossip;
        double t_failure;
        double t_cleanup;
        vector<string> directories;

        VMConfigSettings(int _my_machine_no, int _num_machines, int _introducer_no, vector<string> _all_host_names, vector<string> _all_ips, vector<int> _all_port_no, double _t_gossip, double _t_failure, double _t_cleanup) :
        my_machine_no(_my_machine_no), num_machines(_num_machines), introducer_no(_introducer_no),all_host_names(_all_host_names), all_ips(_all_ips), all_port_no(_all_port_no), t_gossip(_t_gossip), t_failure(_t_failure), t_cleanup(_t_cleanup){};

        VMConfigSettings(int _my_machine_no, int _num_machines, int _introducer_no, vector<string> _all_host_names, vector<string> _all_ips, vector<int> _all_port_no, double _t_gossip, double _t_failure, double _t_cleanup, vector<string> _directories) :
        my_machine_no(_my_machine_no), num_machines(_num_machines), introducer_no(_introducer_no),all_host_names(_all_host_names), all_ips(_all_ips), all_port_no(_all_port_no), t_gossip(_t_gossip), t_failure(_t_failure), t_cleanup(_t_cleanup),
        directories(_directories) {};

        VMConfigSettings() : my_machine_no(0), num_machines(0), introducer_no(0), t_gossip(1), t_failure(4), t_cleanup(2) {};
} VMConfigSettings_t;

VMConfigSettings_t readVMjson();

int evaluateStatus(int status);

enum message_header {
    request_put,
    redirect_put,
    askfor_put,
    send_put_file,
    ack_put,
    request_get,
    redirect_get,
    askfor_get,
    ack_get,
    request_delete,
    redirect_delete,
    ack_delete,
    give_replica_file,
    duplicate_replicas,
    ack_replica,
    request_list,
    send_list,
    request_store,
    handle_store,
    request_grep,
    send_grep,
    new_leader_send_store,
    introduce_request,
    introduce_ack,
    request_multiread
};

typedef struct tcp_message_header
{
    message_header header;
    uint32_t filename_size;
    uint64_t filedata_size;
    bool isMultiread;

    tcp_message_header() : header(request_put), filename_size(0), filedata_size(0), isMultiread(false) {}
    tcp_message_header(message_header _header, uint32_t _filename_size, uint64_t _filedata_size) :
                        header(_header), filename_size(_filename_size), filedata_size(_filedata_size), isMultiread(false) {}
    tcp_message_header(message_header _header, uint32_t _filename_size, uint64_t _filedata_size, bool _isMultiread) :
                        header(_header), filename_size(_filename_size), filedata_size(_filedata_size), isMultiread(_isMultiread) {}
} tcp_message_header_t;

/* helper function for mergeSort */
void merge(int* array, int const left, int const mid, int const right);

/* performs mergeSort algorithm on an array of integers */
void mergeSort(int* array, int const begin, int const end);