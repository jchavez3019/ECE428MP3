#pragma once

#include <bits/stdc++.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <iostream>
#include <sstream>
#include <string.h>
#include <vector>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <ctime>
#include <chrono>
#include <random>
#include <semaphore.h>
#include <mutex>
#include <cmath>
#include <pthread.h>
#include <signal.h>
#include <sys/time.h>
#include "spdlog/spdlog.h"
#include "spdlog/sinks/basic_file_sink.h"
#include "HelperLibrary.hpp"
#include "membershiplist.pb.h"

using namespace std;
using namespace std::literals;

#define DEFAULT_TGOSSIP 1
#define DEFAULT_TFAIL 4
#define DEFAULT_TCLEANUP 2

static const char* STATUS_NAMES[] = {
    "FAILED",
    "RUNNING",
    "LEFT",
    "SUSPICIOUS"
};

static const char* MESSAGE_HEADER_NAMES[] = {
    "ML",
    "ALIVE",
    "INTRODUCE",
    "REMOVED"
};

class FailureDetector {
    private:

        /* Membership List entry */
        typedef struct NodeEntry {
            int machine_no;
            int port_no;
            string host_name;
            int heartbeat;
            int status;
            time_t init_time;
            chrono::steady_clock::time_point curr_time;
            int inc_num;

            struct sockaddr_in entry_servaddr;

            NodeEntry* next;

            /* initialize node entry with necessary configurations */
            NodeEntry(int _usr_machine_no, int _usr_port_no, string _usr_host_name, int _usr_heartbeat, time_t _usr_init_timestamp, int _usr_status, chrono::steady_clock::time_point _usr_curr_time, int _usr_inc_num) : 
            machine_no(_usr_machine_no), 
            port_no(_usr_port_no), 
            host_name(_usr_host_name),
            heartbeat(_usr_heartbeat), 
            status(_usr_status),
            init_time(_usr_init_timestamp), 
            curr_time(_usr_curr_time),
            inc_num(_usr_inc_num),
            next(nullptr) {

                memset(&entry_servaddr, 0, sizeof(entry_servaddr));
                entry_servaddr.sin_family = AF_INET; // IPv4
                entry_servaddr.sin_port = htons(_usr_port_no);

                /* get ip address from host name of the machine */
                struct hostent *host_entry;
                host_entry = gethostbyname(host_name.c_str());
                const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));
                if (inet_pton(AF_INET, curr_ip, &entry_servaddr.sin_addr) <= 0) {
                    printf("\nInvalid address/ Address not supported \n");
                }

            };

            /* initializes blank node entry */
            NodeEntry() :
            machine_no(0), 
            port_no(0), 
            host_name(""),
            heartbeat(0), 
            status(0), 
            init_time(0), 
            curr_time(chrono::steady_clock::now()),
            inc_num(0),
            next(nullptr) {};

        } NodeEntry_t;

        enum status_t {
            FAILED,
            RUNNING,
            LEFT,
            SUSPICIOUS
        };

        enum message_t {
            ML,
            ALIVE,
            INTRODUCE,
            REMOVED
        };

        /* distribution pointers for selecting random target */
        int _drop_rate;

        int _machine_no; // machine number of local VM
        int _port_no;   // port number to use on local VM
        VMConfigSettings_t _vm_obj; // local copy of VM configuration json object
        string _ip_addr; // ip address of local VM
        time_t _curr_timestamp; // timestamp of when local VM last was valid in membership group
        int _introducer_no; // introducer machine number
        double _Tgossip; // interval for gossiping membership list 
        double _Tfail; // interval for failing an entry
        double _Tcleanup; // interval to clean up failed entries 
        NodeEntry_t* _membership_list; // parent node of membership list 
        int _membership_list_size; // size of membership list
        sem_t _ML_sem; // semaphore for accessing membership list 
        sem_t _mode_sem; // semaphore for accessing and changing the Gossip mode 
        sem_t _bw_sem; // semaphore for accessing bandwidth
        int _bytes_used; // bytes used for measuring banwdith
        long int _avg_bw; // measurement of avg bandwidth
        double _bw_time_elapsed; // number of bw iterations
        int _in_sock_fd; // socket file descriptor for listening to incoming udp messages
        struct sockaddr_in _my_servaddr; // the server address that in_sock_fd will bind 
        int _out_sock_fd; // socket file descriptor for listening to incoming udp messages

        pthread_t _thread_out_id; // thread id for thread (udp send) out process
        pthread_t _thread_in_id; // thread id for thread (udp receive) in process
        int _thread_out_stop_flag; // flag to end thread out process
        int _thread_in_stop_flag; // flag to end thread in process

        bool _suspicious_mode;
        int _suspicious_stamp;

        chrono::steady_clock::time_point _last_failed_node_time;
        bool _last_failed_node;

        std::shared_ptr<spdlog::logger> fd_logger;

    public:

        FailureDetector(VMConfigSettings_t vm_obj);

        FailureDetector(VMConfigSettings_t vm_obj, int drop_rate);

        FailureDetector(VMConfigSettings_t vm_obj, int Tgossip, int Tfail, int Tcleanup);

        void begin();

        int enable_suspicion();

        int disable_suspicion();

        string list_mem();
        
        string list_self();

        string list_mode();

        ~FailureDetector();

    private:

        int _init();

        int _delete_member(int machine_no, time_t timestamp);

        int _add_member(int machine_no, int port_no, string host_name, int heartbeat, time_t init_time, int status, int inc_num);

        NodeEntry_t* _find_member(int machine_no, time_t timestamp);

        NodeEntry_t* _find_member_idx(int idx);

        void _remove_all_child_processes();

        NodeEntry_t* _random_running_target();

        NodeEntry_t* _random_suspicious_target();

        int _clean_entries();

        /* construct different types of messages */

        bool _construct_ml_message(string &udp_msg);

        bool _construct_removed_message(string &udp_msg);

        bool _construct_and_send_alive(int new_inc_num);

        bool _construct_and_send_leave();

        /* handles incoming message depending on header */
        void _handle_membershiplist(faultdetection::MemberList rec_proto);

        void _handle_alive(faultdetection::MemberList rec_proto);

        void _handle_introduce(faultdetection::MemberList rec_proto);

        void _handle_removed(faultdetection::MemberList rec_proto);

        /* thread function handlers */

        static void* _thread_out(void* context);

        static void* _thread_in(void* context);

        /* kills the application */
        static void _tstp_handler(int sig_num);
};