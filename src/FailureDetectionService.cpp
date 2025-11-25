#include "FailureDetectionService.hpp"
#include <netinet/in.h>
#include <semaphore.h>
#include <unistd.h>

/*
Description:
    Initialize FailureDetector object with configuration json object and specified times
Inputs:
    VMConfigSettings_t vm_obj -- ip/hostname/port information for all VM's
    int Tgossip -- periodic interval in seconds to gossip messages
    int Tfail -- periodic interval to fail a member
    int Tcleanup -- time before deleting failed machine from membership list
Outputs:
    None
Returns:
    None
*/
FailureDetector::FailureDetector(VMConfigSettings_t vm_obj, int Tgossip, int Tfail, int Tcleanup) {

    /* set periodic times */
    _Tgossip = Tgossip;
    _Tfail = Tfail;
    _Tcleanup = Tcleanup;

    /* save vm_obj for future refernce */
    _vm_obj = vm_obj;

    _drop_rate = 0;

    /* helper function that takes care of the rest of the initialization */
    _init();

}

/*
Description:
    Initialize FailureDetector object with configuration json object 
Inputs:
    VMConfigSettings_t vm_obj -- ip/hostname/port information for all VM's
Outputs:
    None
Returns:
    None
*/
FailureDetector::FailureDetector(VMConfigSettings_t vm_obj) {

    /* save vm_obj for future refernce */
    _vm_obj = vm_obj;

    _drop_rate = 0;

    /* helper function that takes care of the rest of the initialization */
    _init();

}

/*
Description:
    Initialize FailureDetector object with configuration json object and specified drop rate
Inputs:
    VMConfigSettings_t vm_obj -- ip/hostname/port information for all VM's
    int drop_rate -- drop rate of received messages
Outputs:
    None
Returns:
    None
*/
FailureDetector::FailureDetector(VMConfigSettings_t vm_obj, int drop_rate) {

    /* save vm_obj for future refernce */
    _vm_obj = vm_obj;

    _drop_rate = drop_rate;

    /* helper function that takes care of the rest of the initialization */
    _init();

}

/*
Description:
    Helper function that takes care of the rest of the initialization from the constructors
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int FailureDetector::_init() {

    /* initialize values for calculating bandwidth */
    _avg_bw = 0;
    _bytes_used = 0;
    _bw_time_elapsed = 0;


    /* initialize failed node times and flag */
    _last_failed_node = false;

    /* get local machine number */
    int idx = _vm_obj.my_machine_no - 1;
    _machine_no = _vm_obj.my_machine_no;

    /* check if this is the introducer */
    _introducer_no = _vm_obj.introducer_no;

    /* get ip address from host name of the machine */
    string curr_host_name = _vm_obj.all_host_names[idx];
    struct hostent *host_entry;
    host_entry = gethostbyname(curr_host_name.c_str());
    const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));

    _ip_addr = string(curr_ip);
    _port_no = _vm_obj.all_port_no[idx];

    /* set the time interval*/
    _Tgossip = _vm_obj.t_gossip;
    _Tfail = _vm_obj.t_failure;
    _Tcleanup = _vm_obj.t_cleanup;

    /* initialize stop flags */
    _thread_out_stop_flag = 0;
    _thread_in_stop_flag = 0;

    /* should never start with suspicious mode */
    _suspicious_mode = false;
    _suspicious_stamp = 0;

    /* initialize membership list size */
    _membership_list = nullptr;
    _membership_list_size = 0;


    /* intiailize semaphores */
    sem_init(&_ML_sem, 1, 1);
    sem_init(&_mode_sem, 1, 1);
    sem_init(&_bw_sem, 1, 1);

    /* initialize socket file descriptor for sending udp messages */
    int opt = 1;
    if ( (_out_sock_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }
    if (setsockopt(_out_sock_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
    perror("setsockopt on out");
    exit(EXIT_FAILURE);
    }


    /* initialize socket file descriptor for receiving udp messages */
    if ( (_in_sock_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }
    if (setsockopt(_in_sock_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
        perror("setsockopt on in");
        exit(EXIT_FAILURE);
    }
    struct timeval in_sock_timeout;
    in_sock_timeout.tv_sec = 3;
    in_sock_timeout.tv_usec = 3;
    if (setsockopt(_in_sock_fd, SOL_SOCKET, SO_RCVTIMEO, &in_sock_timeout, sizeof(in_sock_timeout))) {
        perror("Could not set time out on incoming socket");
        exit(EXIT_FAILURE);
    }
    // Filling server information
    memset(&_my_servaddr, 0, sizeof(_my_servaddr));
    _my_servaddr.sin_family    = AF_INET; // IPv4
    _my_servaddr.sin_port = htons(_port_no);
    // Convert IPv4 and IPv6 addresses from text to binary
    // form
    if (inet_pton(AF_INET, curr_ip, &_my_servaddr.sin_addr) <= 0) {
        printf("\nInvalid address/ Address not supported \n");
        exit(1);
        // return -1;
    }
    if ( bind(_in_sock_fd, (const struct sockaddr *)&_my_servaddr, sizeof(_my_servaddr)) < 0 ) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    /* initialize signal table */
    struct sigaction sact;
    sigset_t new_mask;
    /* intialize new mask */
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGALRM);
    /* block SIGALRM */
    pthread_sigmask(SIG_BLOCK, &new_mask, nullptr);

    /* change log format*/
    string log_path = "../../log_files/machine."+to_string(_machine_no)+".log";
    /* truncate the log file every time*/
    fd_logger = spdlog::basic_logger_mt("machine_log", log_path, true);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S] %v");

    fd_logger->info("INIT from [{}]", _machine_no);

    int pid = getpid(); // get it as per your OS
    timeval t;
    gettimeofday(&t, NULL);
    srand(t.tv_usec * t.tv_sec * pid);

    // fd_logger->flush();
    return 0;

}

/*
Description:
    Class destructor which cleans up membership list and socket file descriptors, and waits for threads to join
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Kills threads, deletes membership list, closes file descriptors
NOTE:
    Need to modify so that it sends one last gossip with LEAVE status before destructing
*/
FailureDetector::~FailureDetector() {

    /* stop thread out */
    printf("Raised thread termination flag\n");
    _thread_out_stop_flag = 1;
    _thread_in_stop_flag = 1;
    pthread_join(_thread_out_id, nullptr);
    printf("Thread out has successfully joined\n");
    pthread_join(_thread_in_id, nullptr);
    printf("Thread in has successfully joined\n");    
    

    /* delete membership list */
    printf("Removing all ML entries\n");
    _remove_all_child_processes();
    /* close socket file descriptors */
    printf("Closing sockets\n");
    close(_in_sock_fd);
    close(_out_sock_fd);

    
    fd_logger->info("LOCAL_LEAVE [machine {}]", _machine_no);
    // fd_logger->flush();
    

    return;
}

/*
Description:
    Begins by communicating membership to all VM's. Afterwards picks single targets randomly, but on start,
    local VM does not know which other VM's are running. Therefore it must momentarily use large amount of bandwidth
    to communicate with all members
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Instantiates worker threads
    Pushes membership to all other VM's
*/
void FailureDetector::begin() {

    /* add self as ML entry */
    _curr_timestamp = time(nullptr);
    int add_ret = _add_member(_machine_no, _port_no, _vm_obj.all_host_names[_machine_no - 1], 0, _curr_timestamp, RUNNING, 0);
    printf("Added self entry to ML with status %d\n", add_ret);

    /* if not introducer, need to send INTRODUCE message to get membership list */
    if (_introducer_no != _machine_no) {

        /* construct INTRODUCE protobuf message to send to the introducer */
        string send_udp_str;
        faultdetection::MemberList send_proto;
        uint32_t vm_port = 0;
        vm_port = (_machine_no << 16) | _port_no;
        send_proto.set_msg_header(INTRODUCE);
        send_proto.set_vm_port(vm_port);
        send_proto.set_init_time(_curr_timestamp);
        send_proto.SerializeToString(&send_udp_str);

        /* set up udp connection */
        struct sockaddr_in serv_addr;
        memset(&serv_addr, 0, sizeof(serv_addr));
        serv_addr.sin_family = AF_INET; // IPv4
        serv_addr.sin_port = htons(_vm_obj.all_port_no[_introducer_no - 1]);

        /* get ip address from host name of the machine */
        struct hostent *host_entry;
        host_entry = gethostbyname(_vm_obj.all_host_names[_introducer_no - 1].c_str());
        const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));
        if (inet_pton(AF_INET, curr_ip, &serv_addr.sin_addr) <= 0) {
            printf("\nInvalid address/ Address not supported \n");
            exit(1);
            // return -1;
        }

        int sendto_ret = sendto(_out_sock_fd, send_udp_str.c_str(), send_udp_str.length(), MSG_CONFIRM, (const struct sockaddr *) &serv_addr, sizeof(serv_addr));
        if (sendto_ret >= 0) {
            printf("VM %d successfully sent udp packet to introducer %d\n", _machine_no, _introducer_no);
            fd_logger->info("SEND/INTRODUCE On [machine {}] Asking Introducer [machine {}]", _machine_no, _vm_obj.introducer_no);
            sem_wait(&_bw_sem);
            _bytes_used += send_udp_str.length();
            sem_post(&_bw_sem);
        }
        else {
            printf("VM %d failed sending udp packet to introducer %d\n", _machine_no, _introducer_no);
        }
    }

    /* blocks SIGTSTP from main thread (and thus new threads)*/
    sigset_t new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGTSTP);
    pthread_sigmask(SIG_BLOCK, &new_mask, nullptr);
    
    /* create worker threads responsible for receiving and sending gossips */
    pthread_create(&_thread_out_id, nullptr, _thread_out, (void*)this);
    pthread_create(&_thread_in_id, nullptr, _thread_in, (void*)this);

    /* unblock SIGTSTP from main thread */
    pthread_sigmask(SIG_UNBLOCK, &new_mask, nullptr);

    /* register SIGTSTP handler */
    signal(SIGTSTP, _tstp_handler);

}

/*
Description:
    Enables suspicious mode
Inputs:
    None
Outputs:
    None
Returns:
    -1 -- failed
    0 -- success
Effects:
    Puts the system into suspicious mode
    Acquires and releases mode semaphore
*/
int FailureDetector::enable_suspicion() {

    sem_wait(&_mode_sem);

    if (_suspicious_mode == 1) {
        return -1;
    }

    _suspicious_mode = !_suspicious_mode;
    _suspicious_stamp++;

    sem_post(&_mode_sem);

    
    fd_logger->info("CHANGE_MODE From [machine {}] Gossip->Gossip+S", _machine_no);
    // fd_logger->flush();
    
    return 0;
}

/*
Description:
    Disables suspicious mode
Inputs:
    None
Outputs:
    None
Returns:
    -1 -- failed
    0 -- success
Effects:
    Puts the system into suspicious mode
    Acquires and releases mode semaphore
*/
int FailureDetector::disable_suspicion() {

    sem_wait(&_mode_sem);

    if (_suspicious_mode == 0) {
        return -1;
    }

    _suspicious_mode = !_suspicious_mode;
    _suspicious_stamp++;

    sem_post(&_mode_sem);
    
    fd_logger->info("CHANGE_MODE From [machine {}] Gossip+S->Gossip", _machine_no);
    // fd_logger->flush();
    
    return 0;
}

/*
Description: Given a machine number and its intial timestamp, delete it.
Inputs:
    int machine_no -- machine number of entry to delete
    time_t timestamp -- timestamp at which the machine was intiailized
Outputs:
    None
Returns:
    0 -- successful removal
    -1 -- failled removal
Effects:
    Deletes entry in linked list
    Decreases saved ML size
*/
int FailureDetector::_delete_member(int machine_no, time_t timestamp) {
    int deleteStatus = -1;

    NodeEntry_t* currNode = _membership_list;
    NodeEntry_t* prevNode = nullptr;

    if (_membership_list == nullptr) {
        /* list is empty, cannot remove child */
        deleteStatus = -1;
    }
    else if ((_membership_list->machine_no == machine_no) && (_membership_list->init_time == timestamp)) {
        /* child is the parent of the list */
        NodeEntry_t* newParent = _membership_list->next;
        delete _membership_list;
        _membership_list = newParent;
        _membership_list_size--;
        deleteStatus = 0;
    }
    else {
        /* child is not the parent of the list, must be found and removed */
        NodeEntry_t* currNode = _membership_list->next;
        NodeEntry_t* prevNode = _membership_list;
        while (currNode != nullptr) {
            if ((currNode->machine_no == machine_no) && (currNode->init_time == timestamp)) {
                prevNode->next = currNode->next;
                delete currNode;
                deleteStatus = 0;
                _membership_list_size--;
                break;
            }
            prevNode = currNode;
            currNode = currNode->next;
        }
    }

    return deleteStatus;
};

/*
Description:
    Adds entry to membership list
Inputs:
    int machine_no -- machine number of the entry 
    int port_no -- port number of the machine
    string host_name -- host name of the machine
    int heartbeat -- heartbeat counter of the entry
    time_t timestamp -- timestamp of when the entry was created
    bool status -- high if the machine is running
Outputs:
    None
Returns:
    0 -- child successfully appended
    -1 -- entry could not be added
Effects:
    Appends to ML linked list
    Increments the saved size of the membership list
*/
int FailureDetector::_add_member(int machine_no, int port_no, string host_name, int heartbeat, time_t init_time, int status, int inc_num) {

    int addStatus = -1;
    chrono::steady_clock::time_point time_now = chrono::steady_clock::now(); // local time to compare with Tfail and Tcleanup

    if (_membership_list == nullptr) {
        /* List is empty, create the first node and save its pointer */
        _membership_list = new NodeEntry(machine_no, port_no, host_name, heartbeat, init_time, status, time_now, inc_num);
        _membership_list_size++;
        addStatus = 0;
    }
    else {
        /* Appends new child to end of list */
        NodeEntry_t* currNode = _membership_list;
        /* iterate to end of list */
        while (currNode->next != nullptr) {
            currNode = currNode->next;
        }
        currNode->next = new NodeEntry(machine_no, port_no, host_name, heartbeat, init_time, status, time_now, inc_num);
        _membership_list_size++;
        addStatus = 0;
    }

    return addStatus;
}

/*
Description:
    Given a machine number and timestamp, returns a pointer to the ML entry.
Inputs:
    int machine_no -- machine number of entry to return
    time_t timestamp -- timestamp at which the machine was intiailized
Outputs:
    None
Returns:
    NodeEntry_t* -- pointer to requested node
    nullptr -- entry not found
Effects:
    None
*/
FailureDetector::NodeEntry_t* FailureDetector::_find_member(int machine_no, time_t timestamp) {

    /* there are no entries in the membership list */
    if (_membership_list == nullptr) {
        return nullptr;
    }

    /* find and return the entry */
    NodeEntry_t* currNode = _membership_list;
    while (currNode != nullptr) {
        if ((currNode->machine_no == machine_no) && (currNode->init_time == timestamp)) {
            return currNode;
        }

        currNode = currNode->next;
    }

    /* entry was not found, return nullptr */
    return nullptr;
}

/*
Description:
    Returns a membership entry by index if it is valid
Inputs:
    int idx -- index of entry to return
Outputs:
    None
Returns:
    NodeEntry_t* -- node entry matching the index
    nullptr -- null if index is out of bounds
*/
FailureDetector::NodeEntry_t* FailureDetector::_find_member_idx(int idx) {

    /* there are no entries in the membership list */
    if (_membership_list == nullptr) {
        return nullptr;
    }

    /* find and return the entry */
    NodeEntry_t* currNode = _membership_list;
    int curr_idx = 0;

    /* continue until the current node is null or we have matched the index */
    while ((currNode != nullptr) && (curr_idx != idx)) {
        currNode = currNode->next;
        curr_idx++;
    }

    return currNode;
}

/*
Description:
    Removes all entries from the membership list
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Deletes every entry from membership list 
*/
void FailureDetector::_remove_all_child_processes() {
    /* delete the list of child processes */
    NodeEntry_t* currNode = _membership_list;
    NodeEntry_t* nextNode;
    while (currNode != nullptr) {
        nextNode = currNode->next;
        delete currNode;
        currNode = nextNode;
    }
    _membership_list = nullptr;
    _membership_list_size = 0;
}

/*
Description:
    Returns a random gossip target is one is viable, else returns null;
Inputs:
    None
Outputs:
    None
Returns:
    NodeEntry_t* -- node entry that is now the gossip target
    nullptr -- could not find a viable gossip target
Effects:
    None
*/
FailureDetector::NodeEntry_t* FailureDetector::_random_running_target() {

    vector<NodeEntry_t*> entry_ptrs(_membership_list_size, nullptr); // vector of node entry pointers
    int num_valid_targets = 0; // num of viable targets
    NodeEntry_t* currNode = _membership_list;
    while(currNode != nullptr) {

        /* target is valid if it is running and not the local machine */
        if ((currNode->status == RUNNING) && (currNode->machine_no != _machine_no)) {
            entry_ptrs[num_valid_targets] = currNode;
            num_valid_targets++;
        }

        currNode = currNode->next; // increment pointer
    }

    /* no valid targets exist */
    if (num_valid_targets == 0) {
        return nullptr;
    }

    /* select a random valid target */
    int rand_idx = rand() % num_valid_targets;

    /* return random gossip target */
    return entry_ptrs[rand_idx];
}

/*
Description:
    Returns a random gossip target is one is viable, else returns null;
Inputs:
    None
Outputs:
    None
Returns:
    NodeEntry_t* -- node entry that is now the gossip target
    nullptr -- could not find a viable gossip target
Effects:
    None
*/
FailureDetector::NodeEntry_t* FailureDetector::_random_suspicious_target() {

    vector<NodeEntry_t*> entry_ptrs(_membership_list_size, nullptr); // vector of node entry pointers
    int num_valid_targets = 0; // num of viable targets
    NodeEntry_t* currNode = _membership_list;
    while(currNode != nullptr) {

        /* target is valid if it is running and not the local machine */
        if ((currNode->status == SUSPICIOUS) && (currNode->machine_no != _machine_no)) {
            entry_ptrs[num_valid_targets] = currNode;
            num_valid_targets++;
        }

        currNode = currNode->next; // increment pointer
    }

    /* no valid targets exist */
    if (num_valid_targets == 0) {
        return nullptr;
    }

    /* select a random valid target */
    int rand_idx = rand() % num_valid_targets;

    /* return random gossip target */
    return entry_ptrs[rand_idx];
}

/*
Description:
    Should be called before constructing and sending out gossips. Handles 1) failing entries if they have exceeded
    Tfail and 2) removing entries if they are failed and have remained past Tcleanup.
Inputs:
    None
Returns:
    None
Ouputs:
    -1 -- no modifications
    int -- number of entries modified/deleted
Effects:
    Updates entries in membership list
    Removes entries in membership list
NOTE: Could also be responsible for updating heartbeat counter and killing the current process if the local VM gets
    booted from the membership
*/
int FailureDetector::_clean_entries() {

    NodeEntry_t* prevNode = nullptr;
    NodeEntry_t* currNode = _membership_list;
    NodeEntry_t* deleteNode = nullptr;

    /* need to check what mode we are in */
    sem_wait(&_mode_sem);
    bool local_suspicious_mode = _suspicious_mode;
    sem_post(&_mode_sem);

    // time_t time_now = time(nullptr);
    chrono::steady_clock::time_point time_now = chrono::steady_clock::now();

    /* has been 5 seconds since node was failed, allow local fails again */
    if (_last_failed_node && chrono::duration_cast<chrono::milliseconds>(time_now - _last_failed_node_time).count() > 5000) {
        _last_failed_node = false;
    }

    while (currNode != nullptr) {

        /* time elapsed since now and last time the entry was updated */
        // double elapsed_time = difftime(time_now, currNode->curr_time);
        double elapsed_time = chrono::duration_cast<std::chrono::milliseconds>(time_now - currNode->curr_time).count();

        switch (currNode->status)
        {
        
        /* LEFT and FAILED share same cleanup logic */
        case LEFT:
        case FAILED:
            
            /* check if Tcleanup time has passed*/
            if (elapsed_time > (_Tcleanup * 1000)) {
                
                /* if prevNode is nullptr, currNode is the head of the list */
                if (prevNode == nullptr) {
                    _membership_list = currNode->next;
                    deleteNode = currNode;
                    currNode = currNode->next;   
                }
                /* currNode is not head of list, remove naturally */
                else {
                    prevNode->next = currNode->next;
                    deleteNode = currNode;
                    currNode = currNode->next;
                }

                int nodeNo = deleteNode->machine_no;
                delete deleteNode;
                _membership_list_size--;

                fd_logger->info("CLEAN On [machine {}] Cleaning [machine {}] from ML with ELAPSED TIME {} ms", _machine_no, nodeNo, elapsed_time);
                // fd_logger->flush(); 
                /* pointers have been updated accordingly, continue */
                continue;
            }

            break;
        
        case RUNNING:
            
            if (elapsed_time > (_Tfail * 1000)) {

                if (local_suspicious_mode) {
                    currNode->status = SUSPICIOUS;
                    fd_logger->info("SUSPICION On [machine {}] Suspecting [machine {}] As Suspicion with ELAPSED TIME {} ms", _machine_no, currNode->machine_no, elapsed_time);
                    time_t sus_time = time(nullptr);
                    char* sus_time_str = ctime(&sus_time);
                    printf("On VM: %d, marked VM %d as SUSPICIOUS at time %s", _machine_no, currNode->machine_no, sus_time_str);
                    // fd_logger->flush();
                }
                else if (!_last_failed_node) {
                    _last_failed_node = true;
                    _last_failed_node_time = chrono::steady_clock::now();

                    currNode->status = FAILED;

                    time_t sus_time = time(nullptr);
                    char* sus_time_str = ctime(&sus_time);
                    printf("On VM: %d, marked VM %d as FAILED at time %s", _machine_no, currNode->machine_no, sus_time_str);
                    
                    /* send REMOVED to failed node to record positive failure if it is still running */
                    string udp_msg_str;
                    _construct_removed_message(udp_msg_str);
                    if (sendto(_out_sock_fd, udp_msg_str.c_str(), udp_msg_str.length(), MSG_CONFIRM, (const struct sockaddr *) &currNode->entry_servaddr, sizeof(currNode->entry_servaddr)) >= 0 ){
                        sem_wait(&_bw_sem);
                        _bytes_used += udp_msg_str.length();
                        sem_post(&_bw_sem);
                    }
                    fd_logger->info("FAIL On [machine {}] Failing [machine {}] From RUNNING with ELAPSED TIME {}", _machine_no, currNode->machine_no, elapsed_time);
                    // fd_logger->flush();
                }
                
                /* update current timestamp */
                // currNode->curr_time = time(nullptr);
                currNode->curr_time = chrono::steady_clock::now();
            }

            break;
        case SUSPICIOUS:

            /* we are in Gossip not Gossip+S, change node back to RUNNING */
            if (!local_suspicious_mode) {
                currNode->status = RUNNING;
            }
            /* mark node as failed */
            else if (elapsed_time > (_Tfail * 1000)) {
                currNode->status = FAILED;
                // currNode->curr_time = time(nullptr);
                currNode->curr_time = chrono::steady_clock::now();

                time_t sus_time = time(nullptr);
                char* sus_time_str = ctime(&sus_time);
                printf("On VM: %d, marked VM %d as FAILED at time %s", _machine_no, currNode->machine_no, sus_time_str);

                /* send REMOVED to failed node to record positive failure if it is still running */
                string udp_msg_str;
                if (_construct_removed_message(udp_msg_str)) {
                    if (sendto(_out_sock_fd, udp_msg_str.c_str(), udp_msg_str.length(), MSG_CONFIRM, (const struct sockaddr *) &currNode->entry_servaddr, sizeof(currNode->entry_servaddr)) < 0){
                        perror("Constructed but failed to send REMOVED\n");
                    }
                    else {
                        sem_wait(&_bw_sem);
                        _bytes_used += udp_msg_str.length();
                        sem_post(&_bw_sem);
                    }
                    fd_logger->info("FAIL On [machine {}] Failing [machine {}] From SUSPICIOUS with ELAPSED TIME {}", _machine_no, currNode->machine_no, elapsed_time);
                    // fd_logger->flush();
                }
                else {
                    perror("Failed to construct and send REMOVED\n");
                }
                
            }

            break;
        }

        /* increment pointers */
        prevNode = currNode;
        currNode = currNode->next;

    }

    return 0;

}

/*
Description:
    Create ML UDP message to send as a string, returns true if successful
Inputs:
    None
Ouputs:
    string udp_msg -- string where serialized udp message is placed
Returns:
    bool ret_status -- true if successful, false if failed
Effects:
    Acquires and releases mode semaphore
*/
bool FailureDetector::_construct_ml_message(string &udp_msg) {

    /* create protobuf and add ML header*/
    faultdetection::MemberList send_udp;
    send_udp.set_msg_header(ML);

    /* add membership list entries */
    NodeEntry_t* currEntry = _membership_list;
    while(currEntry != nullptr) {
        faultdetection::MemberList_MLEntry* ml_entry = send_udp.add_entries();

        uint32_t vm_port = 0;
        vm_port = (currEntry->machine_no << 16) | _machine_no;
        ml_entry->set_vm_port(vm_port);

        ml_entry->set_heartbeat(currEntry->heartbeat);
        ml_entry->set_status(currEntry->status);
        ml_entry->set_init_time(currEntry->init_time);

        currEntry = currEntry->next; // increment pointer 
    }

    /* add the suspicion mode and stamp */
    sem_wait(&_mode_sem);
    send_udp.set_sus_mode(_suspicious_mode);
    send_udp.set_sus_num(_suspicious_stamp);
    sem_post(&_mode_sem);

    /* serialize to string and return if serialization was successful */
    bool ret_status = send_udp.SerializeToString(&udp_msg);
    return ret_status;
}

/*
Description:
    Create REMOVED UDP message to send as a string, returns true if successful
Inputs:
    None
Ouputs:
    string udp_msg -- string where serialized udp message is placed
Returns:
    bool ret_status -- true if successful, false if failed
Effects:
    None
*/
bool FailureDetector::_construct_removed_message(string &udp_msg) {

    faultdetection::MemberList send_udp;
    send_udp.set_msg_header(REMOVED);

    bool ret_status = send_udp.SerializeToString(&udp_msg);
    return ret_status;

}

/*
Description:
    Create ALIVE UDP message and sends to all entries marked as RUNNING
Inputs:
    int new_inc_num -- the new incarnation number to place into the message
Ouputs:
    None
Returns:
    bool ret_status -- true if successful, false if failed
Effects:
    None
*/
bool FailureDetector::_construct_and_send_alive(int new_inc_num) {

    /* construct and serialize ALIVE message */
    int vm_port = _machine_no << 16;

    string alive_str;
    faultdetection::MemberList alive_proto;
    alive_proto.set_msg_header(ALIVE);
    alive_proto.set_vm_port(vm_port);
    alive_proto.set_init_time(_curr_timestamp);
    alive_proto.set_inc_num(new_inc_num);
    alive_proto.SerializeToString(&alive_str);

    NodeEntry_t* currNode = _membership_list;

    while (currNode != nullptr) {

        if ((currNode->status == RUNNING) || (currNode->status == SUSPICIOUS)) {
            if (sendto(_out_sock_fd, alive_str.c_str(), alive_str.length(), MSG_CONFIRM, (const struct sockaddr *) &currNode->entry_servaddr, sizeof(currNode->entry_servaddr)) >= 0) {
                sem_wait(&_bw_sem);
                _bytes_used += alive_str.length();
                sem_post(&_bw_sem);
            }
            
            fd_logger->info("SEND/ALIVE On [machine {}] Sent To [machine {}]", _machine_no, currNode->machine_no);
        }

        currNode = currNode->next;
    }

    return true;

}

/*
Description:
    Create ML with only self and LEFT status to random target 
Inputs:
    None
Ouputs:
    None
Returns:
    bool ret_status -- true if successful, false if failed
Effects:
    None
*/
bool FailureDetector::_construct_and_send_leave() {

    /* construct and serialize ALIVE message */
    int vm_port = _machine_no << 16;

    string leave_str;
    faultdetection::MemberList leave_proto;
    leave_proto.set_msg_header(ML);
    leave_proto.set_sus_mode(0);
    leave_proto.set_sus_num(0);

    faultdetection::MemberList_MLEntry* entry = leave_proto.add_entries();
    entry->set_vm_port(vm_port);
    entry->set_init_time(_curr_timestamp);
    entry->set_status(LEFT);
    entry->set_inc_num(0);
    entry->set_heartbeat(0);

    leave_proto.SerializeToString(&leave_str);

    NodeEntry_t* randNode = _random_running_target();

    if (randNode == nullptr)
        return false;

    if (sendto(_out_sock_fd, leave_str.c_str(), leave_str.length(), MSG_CONFIRM, (const struct sockaddr *) &randNode->entry_servaddr, sizeof(randNode->entry_servaddr)) < 0) {
        printf("Could not send leave message to target VM %d\n", randNode->machine_no);
        fd_logger->info("SEND/LEFT FAILED On [machine {}] Could Not Send To [machine {}]", _machine_no, randNode->machine_no);
    }
    else {
        fd_logger->info("SEND/LEFT On [machine {}] Sent To [machine {}]", _machine_no, randNode->machine_no);
        sem_wait(&_bw_sem);
        _bytes_used += leave_str.length();
        sem_post(&_bw_sem);
    }

    return true;

}

/*
Description:
    Handles an ML message (UDP message with membership list) and updates entries accordingly
Inputs:
    faultdetection::MemberList rec_proto -- protobuf message that was received
Outputs:
    None
Returns:
    None
Effects:
    Potentially adds entries
    Potentially changes suspicious mode
*/
void FailureDetector::_handle_membershiplist(faultdetection::MemberList rec_proto) {

    int num_entries, vm_no, sender_no, other_heartbeat, status, inc_num;
    time_t timestamp;
    string timestamp_str;
    NodeEntry_t* currEntry;
    num_entries = rec_proto.entries_size();

    /* check if message has a suspicion mode, and if it does, update accordingly */
    sem_wait(&_mode_sem);
    if (rec_proto.has_sus_num() && rec_proto.sus_num() > _suspicious_stamp) {
        _suspicious_stamp = rec_proto.sus_num();
        _suspicious_mode = rec_proto.sus_mode();
    }
    bool local_suspicious_mode = _suspicious_mode;
    sem_post(&_mode_sem);

    /* iterate through all entries in the received udp protobuf */
    /* acquire ML semaphore */
    sem_wait(&_ML_sem);
    for (int i = 0; i < num_entries; i++) {

        /* get current entry and values from other membership list */
        faultdetection::MemberList_MLEntry ent = rec_proto.entries(i);
        timestamp = (time_t)ent.init_time();
        vm_no = ent.vm_port() >> 16;
        sender_no = ent.vm_port() & 0x0000FFFF;
        other_heartbeat = ent.heartbeat();
        status = ent.status();
        inc_num = ent.inc_num();

        /* if receiving a SUSPICIOUS entry but not in Gossip+S mode, skip */
        if (status == SUSPICIOUS && !local_suspicious_mode) {
            continue;
        }

        /* find entry in our membership list that matches the same vm number and timestamp */
        currEntry = _find_member(vm_no, timestamp);

        /* if we do not have the other entry and its status is not FAILED/LEFT, add it to our membership list and continue */
        if ((currEntry == nullptr) && (status != FAILED) && (status != LEFT)) {
            int add_ret = _add_member(vm_no, _vm_obj.all_port_no[vm_no - 1], _vm_obj.all_host_names[vm_no - 1],other_heartbeat, timestamp, status, inc_num);
            // fd_logger->info("VM {} added VM {} with status {} and heartbeat {}", obj_inst->_machine_no, vm_no, status, other_heartbeat);
            timestamp_str = ctime(&timestamp);
            fd_logger->info("ADD/{} On [machine {}] Adding [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status], _machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            // fd_logger->flush();
            continue;
        }
        /* do not care about entry, continue */
        else if (currEntry == nullptr) {
            continue;
        }

        /* if we have the entry, set to ALIVE if they were SUSPICIOUS and we are in Gossip mode */
        if (!local_suspicious_mode && (currEntry->status == SUSPICIOUS)) {
            currEntry->status = ALIVE;
            currEntry->inc_num = 0;
            timestamp_str = ctime(&currEntry->init_time);
            fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status],_machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            // fd_logger->flush();
        }


        switch (status)
        {
        case FAILED:
            
            /* only update if entry was not marked as FAILED before*/
            if (currEntry->status != FAILED) {
                currEntry->status = FAILED;
                // currEntry->curr_time = time(nullptr);
                currEntry->curr_time = chrono::steady_clock::now();
                timestamp_str = ctime(&currEntry->init_time);
                fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status],_machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
                // fd_logger->flush();
            }

            break;
        case SUSPICIOUS:

            /* if we were detected as SUSPICIOUS, let all nodes know you are alive immediately */
            if ((vm_no == _machine_no) && (inc_num >= currEntry->inc_num)) {
                _construct_and_send_alive(inc_num + 1);
            }
            /* merge only if the node is marked as RUNNING */
            else if ((currEntry->status == RUNNING) && (inc_num >= currEntry->inc_num)) {
                currEntry->status = SUSPICIOUS;
                currEntry->inc_num = inc_num;
                chrono::steady_clock::time_point sus_now = chrono::steady_clock::now();
                sus_now += chrono::seconds(5);
                currEntry->curr_time = sus_now; // ideally original suspector allowed to fail the node so add delay
                timestamp_str = ctime(&currEntry->init_time);
                fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status], _machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            }

            break;
        case RUNNING:

            /* only merge if our entry is running and the other heart beat is more fresh */
            if ((currEntry->status == RUNNING) && (other_heartbeat > currEntry->heartbeat)) {
                currEntry->heartbeat = other_heartbeat;
                currEntry->curr_time = chrono::steady_clock::now();
                timestamp_str = ctime(&currEntry->init_time);
                fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status],_machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            }

            break;
        case LEFT:
            /* if marked as FAILED, LEFT message came too late */
            if ((currEntry->status != FAILED) && (currEntry->status != LEFT)) {
                currEntry->status = LEFT;
                currEntry->curr_time = chrono::steady_clock::now();
                timestamp_str = ctime(&currEntry->init_time);
                fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}",STATUS_NAMES[status], _machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            }

            break;
        }

    }

    /* release ML sem */
    sem_post(&_ML_sem);

    return;
}

/*
Description:
    Handles an alive message and sets their entry back to running instead of suspicious
Inputs:
    faultdetection::MemberList rec_proto -- received protobuf message
Outputs:
    None
Returns:
    None
Effects:
    Acquires and releases mode semaphore
    Acquires and releases ML semaphore
*/
void FailureDetector::_handle_alive(faultdetection::MemberList rec_proto) {

    int inc_num = rec_proto.inc_num();
    time_t init_time = rec_proto.init_time();
    int vm_no = rec_proto.vm_port() >> 16;
    int sender_no = rec_proto.vm_port() & 0x0000FFFF;

    /* acquire mode semaphore */
    sem_wait(&_mode_sem);

    /* if not is Gossip+s mode, ignore ALIVE message */
    if (_suspicious_mode == false) {
        sem_post(&_mode_sem);
        return;
    }

    /* assume now in Gossip+S for the rest of the function */
    sem_post(&_mode_sem);

    /* acquire semaphores before reading it */
    sem_wait(&_ML_sem);
    

    NodeEntry_t* currEntry = _find_member(vm_no, init_time);

    /* received alive message but node no longer exists*/
    if (currEntry == nullptr) {
        sem_post(&_ML_sem);
        return;
    }

    /* message came too late, entry was marked failed */
    if (currEntry->status == FAILED) {
        sem_post(&_ML_sem);
        return;
    }
    else if ((currEntry->status == SUSPICIOUS || currEntry->status == RUNNING) && (inc_num > currEntry->inc_num)) {
        currEntry->status = RUNNING;
        currEntry->inc_num = inc_num;
    }

    sem_post(&_ML_sem);
    return;
}

/* 
Description: 
    If this is the introducer, adds to personal ML, and sends ML back to node
Inputs:
    faultdetection::MemberList rec_proto -- received protobuf message
Outputs:
    None
Returns:
    None
Effects:
    Indirectly acquires and releases mode semaphore
    Acquires and releases ML semaphore
*/
void FailureDetector::_handle_introduce(faultdetection::MemberList rec_proto) {

    time_t init_time = rec_proto.init_time();
    string timestamp_str;
    int vm_no = rec_proto.vm_port() >> 16;
    int sender_no = rec_proto.vm_port() & 0x0000FFFF;

    if (_introducer_no != _machine_no) {
        perror("This VM is not the introducer but received an introduce message\n");
        return;
    }

    /* added the node to its membership list */
    sem_wait(&_ML_sem);
    _add_member(vm_no, _vm_obj.all_port_no[vm_no - 1], _vm_obj.all_host_names[vm_no - 1], 0, init_time, RUNNING, 0);
    timestamp_str = ctime(&init_time);
    fd_logger->info("ADD/{} On [machine {}] Add [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[RUNNING], _machine_no, vm_no, 0, 0, timestamp_str.c_str());
    // fd_logger->flush();
    
    /* construct membership list message */
    string ml_udp;
    if (!_construct_ml_message(ml_udp)) {
        perror("Could not construct membership list udp message\n");
        sem_post(&_ML_sem);
        return;
    }

    /* get socket address */
    NodeEntry_t* currNode = _find_member(vm_no, init_time);
    struct sockaddr_in entry_servaddr = currNode->entry_servaddr;

    sem_post(&_ML_sem);

    /* send its membership list back to the node requesting introduction */
    if (sendto(_out_sock_fd, ml_udp.c_str(), ml_udp.length(), MSG_CONFIRM, (const struct sockaddr *) &entry_servaddr, sizeof(entry_servaddr)) >= 0) {
        sem_wait(&_bw_sem);
        _bytes_used += ml_udp.length();
        sem_post(&_bw_sem);
    }

    fd_logger->info("SEND/INTRO_ML On [machine {}] Sent To [machine {}] Replying with membership list to newly joined node", _machine_no, vm_no); 
    // fd_logger->flush();

    return;
}

/* 
Description:
    Handles REMOVED message by logging, closing log file, and terminating the application with a signal
Inputs:
    faultdetection::MemberList rec_proto -- received protobuf message
Outputs:
    None
Returns:
    None
Effects:
    Closes logfile
    TERMINATES application
*/
void FailureDetector::_handle_removed(faultdetection::MemberList rec_proto) {
    /* log the removal */
    // need sender 
    fd_logger->info("REMOVED From [machine ]"); 
    fd_logger->flush();

    /* close the log file */


    /* kill the program by raising SIGTSTP */
    printf("We were removed, raising SIGTSTP signal\n");
    kill(getpid(), SIGTSTP);
}

/*
Description:
    Thread out function which is responsible for selecting a random target every gossip round and sending this machine's membership list.
    Note that thread out inherits the signal mask from the main thread which has blocked SIGALRM, thus we need to unblock it 
    for this thread. 
Inputs:
    void* context -- context ptr that points to this FailureDetector instance
Outputs:
    None
Returns:
    0 -- thread has terminated
Effects:
    Creates timer that emits SIGALRM every Tgossip intervals
    Sends messages over udp socket 
    Acquires and releases ML semaphore
*/
void* FailureDetector::_thread_out(void* context) {

    /* convert arg to object instance */
    FailureDetector* obj_inst = (FailureDetector*)context;

    /* initialize signal table */
    struct sigaction sact;
    sigset_t new_mask;
    /* intialize new mask */
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGALRM);

    /* creates timer that periodically sends SIG_ALRM every Tgossip seconds */
    struct itimerval its;

    its.it_interval.tv_sec = (int)obj_inst->_Tgossip;
    its.it_interval.tv_usec = (int)(obj_inst->_Tgossip * 1000000) % 1000000;
    its.it_value.tv_sec = (int)obj_inst->_Tgossip;
    its.it_value.tv_usec = (int)(obj_inst->_Tgossip * 1000000) % 1000000;

    if (setitimer(ITIMER_REAL, &its, nullptr) != 0) {
        printf("ERROR: Could not set timer\n");
        return 0;
    }

    time_t last_bw_ts = time(nullptr);
    time_t curr_bw_ts;
    int num_iterations = 0;

    /* forever looping thread until stop flag is raised */
    while(!obj_inst->_thread_out_stop_flag) {
        /* wait for SIGALRM that should be generated by the timer */
        int i = sigwaitinfo(&new_mask, nullptr);

        if (i == SIGALRM) {

            /*DEBUG: measuring how long this thread takes */
            // chrono::steady_clock::time_point begin = chrono::steady_clock::now();

            /* check if we are in suspicious mode */
            sem_wait(&obj_inst->_mode_sem);
            bool local_suspicious_mode = obj_inst->_suspicious_mode;
            sem_post(&obj_inst->_mode_sem);

            /* update bandwidth usage */
            // sem_wait(&obj_inst->_bw_sem);

            // curr_bw_ts = time(nullptr);

            // // obj_inst->_avg_bw *= obj_inst->_bw_time_elapsed;
            // // obj_inst->_bw_time_elapsed += difftime(curr_bw_ts, last_bw_ts);
            // // obj_inst->_avg_bw = (obj_inst->_avg_bw + obj_inst->_bytes_used) / obj_inst->_bw_time_elapsed;
            // obj_inst->_avg_bw = floor(obj_inst->_bytes_used*1.0 / difftime(curr_bw_ts, last_bw_ts));
            // obj_inst->_bytes_used = 0;

            // last_bw_ts = curr_bw_ts;

            // sem_post(&obj_inst->_bw_sem);

            // if (num_iterations++ > 10) {
            //     printf("Average Bandwidth: %ld\n", obj_inst->_avg_bw);
            //     num_iterations = 0;
            // }

            /* take membership semaphore */
            sem_wait(&obj_inst->_ML_sem);

            /* increment personal heartbeat counter */
            NodeEntry_t* myEntry = obj_inst->_find_member(obj_inst->_machine_no, obj_inst->_curr_timestamp);
            if (myEntry == nullptr) {
                perror("Could not increase heartbeat counter, continuing thread\n");
                sem_post(&obj_inst->_ML_sem);
                // chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
                // printf("Thread out time | %ld ms\n", chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());
                continue;
            }
            myEntry->heartbeat++;
            // myEntry->curr_time = time(nullptr);
            myEntry->curr_time = chrono::steady_clock::now();

            /* updating/failing/removing entries */
            obj_inst->_clean_entries();

            /* if no other members except the local machine, continue */
            if (obj_inst->_membership_list_size == 1) {
                sem_post(&obj_inst->_ML_sem);
                // chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
                // printf("Thread out time | %ld ms\n", chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());
                continue;
            }

            /* pick random RUNNING member to send gossip list to */
            NodeEntry_t* gossipTarget = obj_inst->_random_running_target();
            NodeEntry_t* suspiciousTarget;

            /* pick random SUSPICIOUS target to send gossip list to */
            if (local_suspicious_mode) {
                suspiciousTarget = obj_inst->_random_suspicious_target();
            }

            /* could not find a viable target, continue */
            if (gossipTarget == nullptr) {
                sem_post(&obj_inst->_ML_sem);
                // chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
                // printf("Thread out time | %ld ms\n", chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());
                continue;
            }

            /* construct gossip */
            string send_udp_str;
            if (!obj_inst->_construct_ml_message(send_udp_str)) {
                sem_post(&obj_inst->_ML_sem);
                // chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
                // printf("Thread out time | %ld ms\n", chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());
                continue;
            }

            /* send message to gossip target */
            if (sendto(obj_inst->_out_sock_fd, send_udp_str.c_str(), send_udp_str.length(), MSG_CONFIRM, (const struct sockaddr *) &gossipTarget->entry_servaddr, sizeof(gossipTarget->entry_servaddr)) >= 0) {
                sem_wait(&obj_inst->_bw_sem);
                obj_inst->_bytes_used += send_udp_str.length();
                sem_post(&obj_inst->_bw_sem);
            }
            obj_inst->fd_logger->info("SEND/ML On [machine {}] Sent To [machine {}] which is a RUNNING target", obj_inst->_machine_no, gossipTarget->machine_no);

            /* send message to suspicious target */
            if (local_suspicious_mode && suspiciousTarget != nullptr) {
                if (sendto(obj_inst->_out_sock_fd, send_udp_str.c_str(), send_udp_str.length(), MSG_CONFIRM, (const struct sockaddr *) &suspiciousTarget->entry_servaddr, sizeof(suspiciousTarget->entry_servaddr)) >= 0){
                    sem_wait(&obj_inst->_bw_sem);
                    obj_inst->_bytes_used += send_udp_str.length();
                    sem_post(&obj_inst->_bw_sem);
                }
                obj_inst->fd_logger->info("SEND/ML On [machine {}] Sent To [machine {}] which is a SUSPICIOUS target", obj_inst->_machine_no, suspiciousTarget->machine_no);
            }

            /* release semaphore */
            sem_post(&obj_inst->_ML_sem);
        }
    }   

    /* disable the itimer */
    its.it_interval.tv_sec = 0;
    its.it_interval.tv_usec = 0;
    its.it_value.tv_sec = 0;
    its.it_value.tv_usec = 0;
    setitimer(ITIMER_REAL, &its, nullptr);

    /* send last Gossip message which is LEAVE */
    sem_wait(&obj_inst->_ML_sem);
    if (!obj_inst->_construct_and_send_leave()) {
        perror("Failed to send LEAVE message\n");
    }
    sem_post(&obj_inst->_ML_sem);

    return 0;
}

/*
Description:
    Thread in function which is responsible for receiving membership lists over udp and merging them into this machines membership list.
    Note that we do not need to block SIGALRM in this function because threads inherit signal masks from the main thread
    that created them. Since SIGALRM is blocked in the _init() function which always happens before the start of threads, thread in and
    thread out will be initialized with SIGALRM also being blocked. 
Inputs:
    void* context -- context ptr that points to this FailureDetector instance
Outputs:
    None
Returns:
    0 -- thread has terminated
Effects:
    Receives messages over udp socket 
    Acquires and releases ML semaphore
*/
void* FailureDetector::_thread_in(void* context) { 

    /* convert arg to object instance */
    FailureDetector* obj_inst = (FailureDetector*)context;

    char buffer[1024];
    struct sockaddr_in cliaddr;
    int n;
    memset(&cliaddr, 0, sizeof(cliaddr));
    socklen_t len;
    len = sizeof(cliaddr);  //len is value/result   
    NodeEntry_t* currEntry;

    /* run endlessly until told to stop */
    while (!obj_inst->_thread_in_stop_flag) {

        /* blocking function which waits for udp message to be received; times out after 3 seconds */
        n = recvfrom(obj_inst->_in_sock_fd, (char *)buffer, 1024, MSG_WAITALL, ( struct sockaddr *) &cliaddr, &len);

        /* check if recvfrom timed out and did not receive udp messages */
        if (n < 0) {
            if ((errno == EAGAIN) || (errno == EWOULDBLOCK)) {
                continue;
            }
            else {
                perror("Received errno that was not EAGAIN or EWOULDBLOCK\n");
                continue;
            }
        }

        /* drop messages based on the drop rate */
        int rand_drop = rand() % 100;
        if (rand_drop < obj_inst->_drop_rate) {
            continue;
        }

        sem_wait(&obj_inst->_bw_sem);
        obj_inst->_bytes_used += n;
        sem_post(&obj_inst->_bw_sem);

        // chrono::steady_clock::time_point begin = chrono::steady_clock::now();

        /* parse the received udp message */
        faultdetection::MemberList rec_proto;
        string rec_str(buffer, n);
        if (!rec_proto.ParseFromString(rec_str)) {
            // fd_logger->critical("Failed to parse protobuf message from {}", sent_addr);
            // fd_logger->flush();
            perror("Failed to parse incoming udp message\n");
            // chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
            // printf("Thread in time | %ld ms\n", chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());
            continue;
        }

        /* handle the message depending on the type of message it is */
        switch (rec_proto.msg_header())
        {
        case ML:
            obj_inst->_handle_membershiplist(rec_proto);
            break;
        case ALIVE:
            obj_inst->_handle_alive(rec_proto);
            break;
        case INTRODUCE:
            obj_inst->_handle_introduce(rec_proto);
            break;
        case REMOVED:
            obj_inst->_handle_removed(rec_proto);
            break;
        }

        // chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        // printf("Thread in time | %ld ms\n", chrono::duration_cast<std::chrono::milliseconds>(end - begin).count());

    }

    return 0;
}

/*
Description:
    Returns a string containing a table of all the entries
Inputs:
    None
Outputs:
    None
Returns:
    string -- formatted table of all entries
Effects:
    Acquires and releases ML semaphore 
*/
string FailureDetector::list_mem() {
    NodeEntry_t* currNode;

    string t1 = "VM No |";
    string t2 = " Timestamp                 |";
    string t3 = " Heartbeat |";
    string t4 = " Status    |";
    string t5 = " Incarnation # ";
    string splitline;
    stringstream buffer;
    splitline.insert(0, t1.size() + t2.size() + t3.size() + t4.size() + t5.size(), '-');

    /* display membership list to terminal */
    buffer <<splitline<<endl;
    buffer << t1 << t2 << t3 << t4 << t5 <<endl;
    currNode = _membership_list;
    while (currNode != nullptr) {

        /* only need sem for reading info, deletion/insertion of nodes are thread safe */
        sem_wait(&_ML_sem);
        string e1 = to_string(currNode->machine_no);
        string e2 = ctime(&currNode->init_time);
        e2[e2.size() - 1] = ' ';
        string e3 = to_string(currNode->heartbeat);
        string e4 = STATUS_NAMES[currNode->status];
        string e5 = to_string(currNode->inc_num);
        sem_post(&_ML_sem);

        e1.insert(e1.size(), t1.size() - 1 - e1.size(), ' ');
        e1.insert(e1.size(), 1, '|');

        e2.insert(e2.size(), t2.size() - 1 - e2.size(), ' ');
        e2.insert(e2.size(), 1, '|');

        e3.insert(e3.size(), t3.size() - 1 - e3.size(), ' ');
        e3.insert(e3.size(), 1, '|');

        e4.insert(e4.size(), t4.size() - 1 - e4.size(), ' ');
        e4.insert(e4.size(), 1, '|');

        e5.insert(e5.size(), t5.size() - 1 - e5.size(), ' ');

        buffer<<e1<<e2<<e3<<e4<<e5<<endl;

        currNode = currNode->next;
    }

    string ret_string = buffer.str();

    return ret_string;
}

/*
Description:
    Returns a string containing self entry
Inputs:
    None
Outputs:
    None
Returns:
    string -- formatted table of self entry
Effects:
    Acquires and releases ML semaphore 
*/
string FailureDetector::list_self() {
    NodeEntry_t* currNode;

    string t1 = "VM No |";
    string t2 = " Timestamp                 |";
    string t3 = " Heartbeat |";
    string t4 = " Status    |";
    string t5 = " Incarnation # ";
    string splitline;
    stringstream buffer;
    splitline.insert(0, t1.size() + t2.size() + t3.size() + t4.size() + t5.size(), '-');

    /* display membership list to terminal */
    buffer <<splitline<<endl;
    buffer << t1 << t2 << t3 << t4 << t5 <<endl;

    sem_wait(&_ML_sem);

    currNode = _find_member(_machine_no,_curr_timestamp);
    if (currNode == nullptr) {
        perror("Self is null in membership list\n");
        sem_post(&_ML_sem);
        return "";
    }

    /* only need sem for reading info, deletion/insertion of nodes are thread safe */
    string e1 = to_string(currNode->machine_no);
    string e2 = ctime(&currNode->init_time);
    e2[e2.size() - 1] = ' ';
    string e3 = to_string(currNode->heartbeat);
    string e4 = STATUS_NAMES[currNode->status];
    string e5 = to_string(currNode->inc_num);
    sem_post(&_ML_sem);

    e1.insert(e1.size(), t1.size() - 1 - e1.size(), ' ');
    e1.insert(e1.size(), 1, '|');

    e2.insert(e2.size(), t2.size() - 1 - e2.size(), ' ');
    e2.insert(e2.size(), 1, '|');

    e3.insert(e3.size(), t3.size() - 1 - e3.size(), ' ');
    e3.insert(e3.size(), 1, '|');

    e4.insert(e4.size(), t4.size() - 1 - e4.size(), ' ');
    e4.insert(e4.size(), 1, '|');

    e5.insert(e5.size(), t5.size() - 1 - e5.size(), ' ');

    buffer<<e1<<e2<<e3<<e4<<e5<<endl;

    string ret_string = buffer.str();

    return ret_string;
}

/*
Description:
    Returns a string containing the mode
Inputs:
    None
Outputs:
    None
Returns:
    string -- formatted string of mode
Effects:
    Acquires and releases mode semaphore 
*/
string FailureDetector::list_mode() {

    /* not placing these strings, only using them to get splitline length */
    string t1 = "VM No |";
    string t2 = " Timestamp                 |";
    string t3 = " Heartbeat |";
    string t4 = " Status    |";
    string t5 = " Incarnation # ";
    string splitline;
    stringstream buffer;
    splitline.insert(0, t1.size() + t2.size() + t3.size() + t4.size() + t5.size(), '-');

    /* display membership list to terminal */
    buffer <<splitline<<endl;
    
    sem_wait(&_mode_sem);
    buffer << "Suspicious mode set to " << _suspicious_mode << " with counter " << _suspicious_stamp << endl;
    sem_post(&_mode_sem);

    string ret_string = buffer.str();

    return ret_string;

}

void FailureDetector::_tstp_handler(int sig_num) {
    printf("Node marked failed by another member, crashing application\n");
    signal(SIGTSTP, SIG_DFL);
    raise(SIGTSTP);
    exit(sig_num);
}