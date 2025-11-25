#pragma once


#include <bits/stdc++.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <iostream>
#include <sstream>
#include <string.h>
#include <vector>
#include <unordered_map>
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
#include <filesystem>
#include <dirent.h> 

#include "spdlog/spdlog.h"
#include "spdlog/sinks/basic_file_sink.h"
#include "HelperLibrary.hpp"
#include "membershiplist.pb.h"
#include "ThreadPoolClass.hpp"
#include "TerminalInput.hpp"

using namespace std;
using namespace std::literals;
namespace fs = filesystem;


#define DEFAULT_TGOSSIP 1
#define DEFAULT_TFAIL 4
#define DEFAULT_TCLEANUP 2
#define MAX_CONNECTIONS 20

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

class SDFSClass {
    private:

        /*******************************************************************************/
        /**                             SDFS Main                                     **/
        /*******************************************************************************/

        ThreadPool* _thread_pool;

        std::condition_variable current_command_condition;
        std::mutex command_mutex;
        int done_command;


        /*******************************************************************************/
        /**                             SDFS Leadership                               **/
        /*******************************************************************************/

        typedef struct QueueObject {

            int client_vm;
            char operation;
            QueueObject* next;
            bool isMultiRead;

            QueueObject(int _vm, char _operation, bool _isMultiRead) : client_vm(_vm), operation(_operation), next(nullptr) , isMultiRead(_isMultiRead) {}
            QueueObject(int _vm, char _operation) : client_vm(_vm), operation(_operation), next(nullptr) , isMultiRead(false) {}
            QueueObject() : client_vm(0), operation('I'), next(nullptr), isMultiRead(false){}

        } QueueObject_t;

        typedef struct FileInfoEntry {
            int* fileOwnership;
            string fileName; 
            char preferred_queue;
            QueueObject_t* wq; // write queue
            int wc; // write counter
            QueueObject_t* rq; // read queue
            int rc; // read counter
            
            // for first vm doing work
            int vm_no_1; // current vm serving the job (only necessary for reads)
            char c_o1; // current operation
            void* status1; // current job status

            // for second vm doing work
            int vm_no_2; // current vm serving the job (only necessary for reads)
            char c_o2; // current operation
            void* status2; // current job status

            time_t write_timestamp; // when file was last updated

            FileInfoEntry() {
                fileName = "";

                status1 = nullptr;
                status2 = nullptr;
                wq = nullptr;
                rq = nullptr;
                c_o1 = 'I';
                c_o2 = 'I';
                vm_no_1 = 0;
                vm_no_2 = 0;
                wc = 0;
                rc = 0;

                preferred_queue = 'R';

                /* init the array that lists the VMs that own the file*/
                /* first entry is the owner, the rest are replicas*/
                /* 0 indicates that it has not been assigned to a VM */
                fileOwnership = new int[4];
                for (int i = 0; i < 4; i++) {
                    fileOwnership[i] = 0;
                }

            }

            ~FileInfoEntry() {
                fileName = "";

                /* delete the queues */
                QueueObject_t* currWQ = wq;
                QueueObject_t* nextWQ;
                QueueObject_t* currRQ = rq;
                QueueObject_t* nextRQ;
                while (currWQ != nullptr) {
                    nextWQ = currWQ->next;
                    delete currWQ;
                    currWQ = nextWQ;
                }
                while (currRQ != nullptr) {
                    nextRQ = currRQ->next;
                    delete currRQ;
                    currRQ = nextRQ;
                }

                /* delete current jobs */
                if (!status1) {
                    switch (c_o1) {
                        case 'W': delete (PutStatus_t*)status1;
                        case 'R': delete (GetStatus_t*)status1;
                    }
                }                
                if (!status2) {
                    switch (c_o2) {
                        case 'W': delete (PutStatus_t*)status2;
                        case 'R': delete (GetStatus_t*)status2;
                    }
                }

                /* delete ownership array */
                delete [] fileOwnership;

            }

        } FileInfoEntry_t;

        typedef struct GetStatus {
            bool* job_status;

            GetStatus() {
                job_status = new bool[1];
            }

            ~GetStatus() {
                if (!job_status)
                    delete [] job_status;
            }
        } GetStatus_t;

        typedef struct PutStatus {
            bool* job_status;
            bool isDelete;

            PutStatus() {
                job_status = new bool[4];
                isDelete = false;
            }

            PutStatus(bool _isDelete) {
                job_status = new bool[4];
                isDelete = _isDelete;
            }

            ~PutStatus() {
                if (!job_status)
                    delete [] job_status;
            }
        } PutStatus_t;

        // typedef struct DeleteStatus {
        //     bool* job_status;

        //     DeleteStatus() {
        //         job_status = new bool[4];
        //     }

        //     ~DeleteStatus() {
        //         if (!job_status)
        //             delete [] job_status;
        //     }
        // } DeleteStatus_t;

        unordered_map<string, FileInfoEntry_t*>* _file_map; // holds file and job information
        sem_t _file_map_sem; // semaphore for accessing the file map

        /* intermediary pointers to check if we have gotten acknowledgements */
        int* _functional_vm_snapshot;
        int _functional_size;
        bool* _functional_vm_response;

        /*******************************************************************************/
        /**                             SDFS Commands                                 **/
        /*******************************************************************************/

        string _cur_filename;
        string _cur_sdfs_filename;

        /*******************************************************************************/
        /**                             Membership List                               **/
        /*******************************************************************************/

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

        int _machine_no; // machine number of local VM
        int _udp_port_no;   // port number for the udp connection
        int _tcp_port_no; // port number for the tcp connection 
        VMConfigSettings_t _vm_obj; // local copy of VM configuration json object
        string _ip_addr; // ip address of local VM
        time_t _curr_timestamp; // timestamp of when local VM last was valid in membership group
        int _introducer_no; // introducer machine number

        int _leader_no; // leader machine number

        double _Tgossip; // interval for gossiping membership list 
        double _Tfail; // interval for failing an entry
        double _Tcleanup; // interval to clean up failed entries 
        NodeEntry_t* _membership_list; // parent node of membership list 
        int _membership_list_size; // size of membership list
        sem_t _ML_sem; // semaphore for accessing membership list 
        // sem_t _mode_sem; // semaphore for accessing and changing the Gossip mode 
        sem_t _bw_sem; // semaphore for accessing bandwidth
        int _bytes_used; // bytes used for measuring banwdith
        long int _avg_bw; // measurement of avg bandwidth
        double _bw_time_elapsed; // number of bw iterations

        int _in_udp_sock_fd; // socket file descriptor for listening to incoming udp messages
        int _out_udp_sock_fd; // socket file descriptor for listening to incoming udp messages
        int _in_tcp_sock_fd; // socket file descriptor for listening to incoming tcp messages
        // int _out_tcp_sock_fd; // socket file descriptor for sending out tcp messages
        struct sockaddr_in _my_udp_servaddr; // the udp server address that in_sock_fd will bind 
        struct sockaddr_in _my_tcp_servaddr; // the tcp server address 

        pthread_t _thread_out_id; // thread id for thread (udp send) out process
        pthread_t _thread_in_id; // thread id for thread (udp receive) in process
        pthread_t _thread_in_tcp_id; // thread if for thread (tcp receive) in process
        int _thread_out_stop_flag; // flag to end thread out process
        int _thread_in_stop_flag; // flag to end thread in process

        chrono::steady_clock::time_point _last_failed_node_time;
        bool _last_failed_node;

        std::shared_ptr<spdlog::logger> fd_logger;

    public:

        SDFSClass(VMConfigSettings_t vm_obj);

        void begin();

        string list_mem();
        
        string list_self();

        string list_mode();

        int get_machine_no();

        int request_put_command(string localFilename, string sdfsFilename);

        int request_get_command(string sdfsFilename, string localFilename);

        int request_delete_command(string sdfsFilename);

        int request_store_command(int);

        int request_ls_command(string);

        int request_multiread_command(string sdfsFilename, string vms);

        int request_grep_command(string grepCmd,int tar);

        int request_local_grep_command(string grepCmd);

        int request_local_cat_command(string catCmd);

        ~SDFSClass();

    private: 

        /*******************************************************************************/
        /**                             SDFS Main                                     **/
        /*******************************************************************************/

        int _init();

        unsigned int _hash(const std::string &key, int num_vms);

        int _form_outgoing_tcp_connection(int vm_target, int & client_fd);
        
        static void* receive_tcp_connnection(void*);

        /*******************************************************************************/
        /**                             SDFS Leadership                               **/
        /*******************************************************************************/

        int _redirect_put(int new_socket, int filename_size, int filedata_size);

        int _redirect_get(int new_socket, int filename_size, int filedata_size);

        int _redirect_delete(int new_socket, int filename_size);

        int _init_as_leader();

        int _finish_leader_initialization();

        void _ask_vm_store(int target_vm);

        void _on_node_join(int vm_no);

        void _on_node_failures(vector<int> nodeFailures);

        int _assign_new_replica(int* fileOwnership ,int* aliveVMs, int aliveVMs_size, string filename);

        void _remove_item_from_queue(QueueObject_t** root, int vm_no);

        bool _shift_ownership_left(int* fileOwnership);

        int _ack_put(int new_socket, int filename_size, int filedata_size);

        int _ack_get(int new_socket, int filename_size, int filedata_size);

        int _ack_delete(int new_socket, int filename_size, int filedata_size);

        int _request_duplication(string sdfsfilename, int file_owner, int* vm_targets, int vm_targets_size);

        void _ack_duplication(int new_socket, uint32_t filename_size, uint64_t filedata_size);

        void _append_job_to_queue(QueueObject_t* root, QueueObject_t* job);

        void _append_job_to_queue(QueueObject_t** queue_root, QueueObject_t* job);

        void _queue_next_job(FileInfoEntry_t* entry);

        void _send_assigned_job(message_header msg_hdr, int target_vm, int client_vm, string sdfsfilename, bool isMultiread=false);

        void _handle_multiread(int new_socket, uint32_t filename_size, uint64_t filedata_size);

        /*******************************************************************************/
        /**                             SDFS Commands                                 **/
        /*******************************************************************************/

        void _client_handle_put(int);

        void _host_handle_put(int new_socket, uint32_t filename_size, uint64_t filedata_size);
        
        int _client_handle_get(int new_socket, uint32_t filename_size, uint64_t filedata_size, bool multiread_mode);

        int _host_handle_get(int new_socket, uint32_t filename_size, uint64_t filedata_size, bool multiread_mode);

        int _handle_delete(int new_socket, uint32_t filename_size);
        
        int _handle_ls(int new_socket, uint32_t filename_size, uint64_t filedata_size);

        int _handle_store(int);

        int _handle_grep(int);

        int _give_replica(int, uint32_t filename_size, uint64_t filedata_size);

        int _receive_replica(int new_socket, uint32_t filename_size, uint64_t filedata_size); 

        void _raise_condition();

        /*******************************************************************************/
        /**                             Membership List                               **/
        /*******************************************************************************/

        int _delete_member(int machine_no, time_t timestamp);

        int _get_alive_snapshot(int** usr_list);

        int _add_member(int machine_no, int port_no, string host_name, int heartbeat, time_t init_time, int status, int inc_num);

        NodeEntry_t* _find_member(int machine_no, time_t timestamp);

        NodeEntry_t* _find_member_idx(int idx);

        void _remove_all_child_processes();

        NodeEntry_t* _random_running_target();

        NodeEntry_t* _random_suspicious_target();

        int _clean_entries();

        /* handle member introductions */

        int _send_introduce_req(int vm_no);

        void _ack_introduce_req(int new_socket, uint32_t filename_size, uint64_t filedata_size);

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