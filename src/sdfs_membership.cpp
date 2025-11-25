#include "sdfs_class.hpp"
#include <cstdio>
#include <netinet/in.h>
#include <semaphore.h>
#include <unistd.h>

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
void SDFSClass::begin() {

    /* add self as ML entry */
    _curr_timestamp = time(nullptr);
    sem_wait(&_ML_sem);
    int add_ret = _add_member(_machine_no, _udp_port_no, _vm_obj.all_host_names[_machine_no - 1], 0, _curr_timestamp, RUNNING, 0);
    sem_post(&_ML_sem);
    printf("Added self entry to ML with status %d\n", add_ret);

    fd_logger->info("INITIALIZATION: beginning to look for another vm");

    /* iterate through all VM's to check if one is alive */
    bool found_leader = false;
    for (int i = 1; i <= 10; i++) {
        if (i == _machine_no) {
            continue;
        }

        /* attempt to form tcp connection and get membership list */
        if (_send_introduce_req(i) == 0) {
            found_leader = true;
            break;
        }
    }
    fd_logger->flush();

    /* if no leader was found, declare this vm as the new leader and begin the init_leader process */
    if (!found_leader) {
        fd_logger->info("No other VMs found, initializing this VM as the leader");
        fd_logger->flush();
        _leader_no = _machine_no;
        _init_as_leader();
    }

    /* blocks SIGTSTP from main thread (and thus new threads)*/
    sigset_t new_mask;
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGTSTP);
    pthread_sigmask(SIG_BLOCK, &new_mask, nullptr);
    
    /* create worker threads responsible for receiving and sending gossips */
    pthread_create(&_thread_out_id, nullptr, _thread_out, (void*)this);
    pthread_create(&_thread_in_id, nullptr, _thread_in, (void*)this);
    // create the thread for receiving tcp message
    pthread_create(&_thread_in_tcp_id, nullptr, receive_tcp_connnection, (void*)this);
    fd_logger->info("INITIALIZATION: created threads for listening and sending udp messages");
    fd_logger->flush();

    /* unblock SIGTSTP from main thread */
    pthread_sigmask(SIG_UNBLOCK, &new_mask, nullptr);

    /* register SIGTSTP handler */
    signal(SIGTSTP, _tstp_handler);

    printf("Finished initialization of this vm; group leader is vm %d\n", _leader_no);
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
int SDFSClass::_delete_member(int machine_no, time_t timestamp) {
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

/* this returns a list of vms that are ALIVE or SUSPICIOUS as well as the size of the list */
int SDFSClass::_get_alive_snapshot(int** usr_list) {

    fd_logger->info("FUNCTION: <_get_alive_snapshot> Starting alive vm snapshot");
    fd_logger->flush();

    vector<int> alive_vms;
    NodeEntry_t* currNode;

    /* find all the vms that are alive in the membership list */
    sem_wait(&_ML_sem);
    currNode = _membership_list;
    while(currNode != nullptr) {
        if (currNode->status == RUNNING) {
            alive_vms.push_back(currNode->machine_no);
        }
        currNode = currNode->next;
    }
    sem_post(&_ML_sem);

    /* allocate on the heap all the VMs that are alive */
    int ret_size = alive_vms.size();
    int * alive_vms_ptr = new int[ret_size];
    for (int i = 0; i < ret_size; i++) {
        alive_vms_ptr[i] = alive_vms[i];
    }

    fd_logger->info("FUNCTION: <_get_alive_snapshot> Finished finding snapshot of size {}, beginning merge sort on list", ret_size);
    fd_logger->flush();

    /* sort the array */
    mergeSort(alive_vms_ptr, 0, ret_size - 1);

    /* get the user's ptr to point to this list */
    *usr_list = alive_vms_ptr;

    fd_logger->info("FUNCTION: <_get_alive_snapshot> Finished mergeSort on snapshot, returning snapshot and size of it");
    fd_logger->flush();

    /* return the size of the list */
    return ret_size;
}

/* new function which uses a tcp connection to send introduce */
/* returns -1 if failed, 0 on success */
int SDFSClass::_send_introduce_req(int vm_no) {
    int ignore_bytes;

    printf("Sending introduce request to vm %d\n", vm_no);

    /* form tcp connection */
    int client_fd;
    if (_form_outgoing_tcp_connection(vm_no, client_fd) < 0) {
        perror("Error forming outgoing tcp connection in _request_duplication");
        return -1;
    }

    fd_logger->info("INITIALIZATION: formed outgoing connection with vm {}", vm_no);
    fd_logger->flush();

    /* construct INTRODUCE protobuf message to send to the introducer */
    string send_udp_str;
    faultdetection::MemberList send_proto;
    uint32_t vm_port = 0;
    vm_port = (_machine_no << 16) | _udp_port_no;
    send_proto.set_msg_header(INTRODUCE);
    send_proto.set_vm_port(vm_port);
    send_proto.set_init_time(_curr_timestamp);
    send_proto.SerializeToString(&send_udp_str);

    /* send message header */
    tcp_message_header_t msg_hdr = tcp_message_header(introduce_request, 0, send_udp_str.length());

    /* send tcp header */
    if (send(client_fd, &msg_hdr, sizeof(msg_hdr), 0) < 0) {
        perror("Error sending message header in _send_introduce_req\n");
        close(client_fd);
        return -1;
    }

    /* send protobuf data */
    if (send(client_fd, send_udp_str.c_str(), send_udp_str.length(), 0) < 0) {
        perror("Error sending protobuf data in _send_introduce_req\n");
        close(client_fd);
        return -1;
    }

    fd_logger->info("INITIALIZATION: send message ehader and protobuf to vm {}", vm_no);
    fd_logger->flush();

    /* block to receive response from the vm */
    tcp_message_header_t rec_hdr;
    ignore_bytes = read(client_fd, &rec_hdr, sizeof(rec_hdr));

    /* make sure the response was to the introduce request */
    if (rec_hdr.header != introduce_ack) {
        perror("Did not get right response back in _send_introduce_req\n");
        close(client_fd);
        return -1;
    }

    /* this vm will only receive who the leader is, but is not part of the gossip system */
    ignore_bytes = read(client_fd, &_leader_no, rec_hdr.filedata_size);

    /* close connection with vm */
    close(client_fd);

    fd_logger->info("INITIALIZATION: received message header and leader from vm {}, the leader is now {}", vm_no, _leader_no);
    fd_logger->flush();

    return 0;
}

/* new functions which acknowledges an introduce request and sends back membership list as a protobuf */
void SDFSClass::_ack_introduce_req(int new_socket, uint32_t filename_size, uint64_t filedata_size) {
    int ignore_bytes;
    /* deconstruct tcp data to protobuf */
    string introduce_protobuf_str(filedata_size, ' ');
    ignore_bytes = read(new_socket, &introduce_protobuf_str[0], filedata_size);
    faultdetection::MemberList rec_proto;
    rec_proto.ParseFromString(introduce_protobuf_str);

    if (rec_proto.msg_header() != INTRODUCE) {
        perror("Deconstructed a protobuf message in _ack_introduce_req that does not have INTRODUCE header\n");
        return;
    }
    
    time_t init_time = rec_proto.init_time();
    string timestamp_str;
    int vm_no = rec_proto.vm_port() >> 16;
    int sender_no = rec_proto.vm_port() & 0x0000FFFF;

    // fd_logger->info("INTRODUCE REQ: Leader is responding to VM {} request to be introduced to the group");
    // fd_logger->flush();

    /* added the node to its membership list */
    sem_wait(&_ML_sem);
    _add_member(vm_no, _vm_obj.all_port_no[vm_no - 1], _vm_obj.all_host_names[vm_no - 1], 0, init_time, RUNNING, 0);
    timestamp_str = ctime(&init_time);
    // fd_logger->info("ADD/{} On [machine {}] Add [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[RUNNING], _machine_no, vm_no, 0, 0, timestamp_str.c_str());
    sem_post(&_ML_sem);

    /* new vm is not part of Gossip system, simply send back who the current leader is */
    tcp_message_header_t vm_resp;
    vm_resp.header = introduce_ack;
    vm_resp.filedata_size = sizeof(_leader_no);
    if (send(new_socket, &vm_resp, sizeof(vm_resp), 0) < 0) {
        perror("ERROR: could not send introduce ack back to new vm");
    }
    if (send(new_socket, &_leader_no, sizeof(_leader_no), 0) < 0) {
        perror("ERROR: could not send who the leader is back to the new vm");
    }

    // fd_logger->info("SEND/INTRO_ML On [machine {}] Sent To [machine {}] Replying with membership list to newly joined node", _machine_no, vm_no); 

    /* finally send deal with giving this new node replicas */
    auto fn = bind(mem_fn(&SDFSClass::_on_node_join), this, vm_no);
    _thread_pool->QueueJob(fn);
    
    return;
}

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
int SDFSClass::_add_member(int machine_no, int port_no, string host_name, int heartbeat, time_t init_time, int status, int inc_num) {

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
SDFSClass::NodeEntry_t* SDFSClass::_find_member(int machine_no, time_t timestamp) {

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
SDFSClass::NodeEntry_t* SDFSClass::_find_member_idx(int idx) {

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
void SDFSClass::_remove_all_child_processes() {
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
SDFSClass::NodeEntry_t* SDFSClass::_random_running_target() {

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
SDFSClass::NodeEntry_t* SDFSClass::_random_suspicious_target() {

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
int SDFSClass::_clean_entries() {

    NodeEntry_t* prevNode = nullptr;
    NodeEntry_t* currNode = _membership_list;
    NodeEntry_t* deleteNode = nullptr;

    vector<int> failedNodes;

    // time_t time_now = time(nullptr);
    chrono::steady_clock::time_point time_now = chrono::steady_clock::now();

    /* has been 5 seconds since node was failed, allow local fails again */
    if (_last_failed_node && chrono::duration_cast<chrono::milliseconds>(time_now - _last_failed_node_time).count() > 5000) {
        _last_failed_node = false;
    }

    while (currNode != nullptr) {

        int currVm = currNode->machine_no;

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

                // fd_logger->info("CLEAN On [machine {}] Cleaning [machine {}] from ML with ELAPSED TIME {} ms", _machine_no, nodeNo, elapsed_time);
                // fd_logger->flush(); 
                /* pointers have been updated accordingly, continue */
                continue;
            }

            break;
        
        case RUNNING:
            
            if (elapsed_time > (_Tfail * 1000)) {

                currNode->status = SUSPICIOUS;
                // fd_logger->info("SUSPICION On [machine {}] Suspecting [machine {}] As Suspicion with ELAPSED TIME {} ms", _machine_no, currNode->machine_no, elapsed_time);
                time_t sus_time = time(nullptr);
                char* sus_time_str = ctime(&sus_time);
                printf("On VM: %d, marked VM %d as SUSPICIOUS at time %s", _machine_no, currNode->machine_no, sus_time_str);

                if (!_last_failed_node) {
                    _last_failed_node = true;
                    _last_failed_node_time = chrono::steady_clock::now();

                    currNode->status = FAILED;

                    time_t sus_time = time(nullptr);
                    char* sus_time_str = ctime(&sus_time);
                    printf("On VM: %d, marked VM %d as FAILED at time %s", _machine_no, currNode->machine_no, sus_time_str);
                    
                    /* send REMOVED to failed node to record positive failure if it is still running */
                    string udp_msg_str;
                    _construct_removed_message(udp_msg_str);
                    if (sendto(_out_udp_sock_fd, udp_msg_str.c_str(), udp_msg_str.length(), MSG_CONFIRM, (const struct sockaddr *) &currNode->entry_servaddr, sizeof(currNode->entry_servaddr)) >= 0 ){
                        sem_wait(&_bw_sem);
                        _bytes_used += udp_msg_str.length();
                        sem_post(&_bw_sem);
                    }
                    // fd_logger->info("FAIL On [machine {}] Failing [machine {}] From RUNNING with ELAPSED TIME {}", _machine_no, currNode->machine_no, elapsed_time);
                    failedNodes.push_back(currVm);
                }
                
                /* update current timestamp */
                // currNode->curr_time = time(nullptr);
                currNode->curr_time = chrono::steady_clock::now();
            }

            break;
        case SUSPICIOUS:

            /* mark node as failed */
            if (elapsed_time > (_Tfail * 1000)) {
                currNode->status = FAILED;
                // currNode->curr_time = time(nullptr);
                currNode->curr_time = chrono::steady_clock::now();

                time_t sus_time = time(nullptr);
                char* sus_time_str = ctime(&sus_time);
                printf("On VM: %d, marked VM %d as FAILED at time %s", _machine_no, currNode->machine_no, sus_time_str);
                failedNodes.push_back(currVm);

                /* send REMOVED to failed node to record positive failure if it is still running */
                string udp_msg_str;
                if (_construct_removed_message(udp_msg_str)) {
                    if (sendto(_out_udp_sock_fd, udp_msg_str.c_str(), udp_msg_str.length(), MSG_CONFIRM, (const struct sockaddr *) &currNode->entry_servaddr, sizeof(currNode->entry_servaddr)) < 0){
                        perror("Constructed but failed to send REMOVED\n");
                    }
                    else {
                        sem_wait(&_bw_sem);
                        _bytes_used += udp_msg_str.length();
                        sem_post(&_bw_sem);
                    }
                    // fd_logger->info("FAIL On [machine {}] Failing [machine {}] From SUSPICIOUS with ELAPSED TIME {}", _machine_no, currNode->machine_no, elapsed_time);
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

    /* WARNING may have to double check this, would take too long on leader messing with udp */
    /* send node failures/leaves to leader side (if this vm is the leader) so that it can deal with replication */
    if ((_machine_no == _leader_no) && (failedNodes.size() > 0)) {
        auto fn = bind(mem_fn(&SDFSClass::_on_node_failures), this, failedNodes);
        _thread_pool->QueueJob(fn);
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
bool SDFSClass::_construct_ml_message(string &udp_msg) {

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
bool SDFSClass::_construct_removed_message(string &udp_msg) {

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
bool SDFSClass::_construct_and_send_alive(int new_inc_num) {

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
            if (sendto(_out_udp_sock_fd, alive_str.c_str(), alive_str.length(), MSG_CONFIRM, (const struct sockaddr *) &currNode->entry_servaddr, sizeof(currNode->entry_servaddr)) >= 0) {
                sem_wait(&_bw_sem);
                _bytes_used += alive_str.length();
                sem_post(&_bw_sem);
            }
            
            // fd_logger->info("SEND/ALIVE On [machine {}] Sent To [machine {}]", _machine_no, currNode->machine_no);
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
bool SDFSClass::_construct_and_send_leave() {

    /* construct and serialize ALIVE message */
    int vm_port = _machine_no << 16;

    string leave_str;
    faultdetection::MemberList leave_proto;
    leave_proto.set_msg_header(ML);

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

    if (sendto(_out_udp_sock_fd, leave_str.c_str(), leave_str.length(), MSG_CONFIRM, (const struct sockaddr *) &randNode->entry_servaddr, sizeof(randNode->entry_servaddr)) < 0) {
        printf("Could not send leave message to target VM %d\n", randNode->machine_no);
        // fd_logger->info("SEND/LEFT FAILED On [machine {}] Could Not Send To [machine {}]", _machine_no, randNode->machine_no);
    }
    else {
        // fd_logger->info("SEND/LEFT On [machine {}] Sent To [machine {}]", _machine_no, randNode->machine_no);
        // sem_wait(&_bw_sem);
        // _bytes_used += leave_str.length();
        // sem_post(&_bw_sem);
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
void SDFSClass::_handle_membershiplist(faultdetection::MemberList rec_proto) {

    int num_entries, vm_no, sender_no, other_heartbeat, status, inc_num;
    time_t timestamp;
    string timestamp_str;
    NodeEntry_t* currEntry;
    num_entries = rec_proto.entries_size();

    vector<int> failedNodes; // includes nodes that have failed and/or left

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

        /* find entry in our membership list that matches the same vm number and timestamp */
        currEntry = _find_member(vm_no, timestamp);

        /* if we do not have the other entry and its status is not FAILED/LEFT, add it to our membership list and continue */
        if ((currEntry == nullptr) && (status != FAILED) && (status != LEFT)) {
            int add_ret = _add_member(vm_no, _vm_obj.all_port_no[vm_no - 1], _vm_obj.all_host_names[vm_no - 1],other_heartbeat, timestamp, status, inc_num);
            // fd_logger->info("VM {} added VM {} with status {} and heartbeat {}", obj_inst->_machine_no, vm_no, status, other_heartbeat);
            timestamp_str = ctime(&timestamp);
            // fd_logger->info("ADD/{} On [machine {}] Adding [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status], _machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            // fd_logger->flush();
            // newlyJoinedNodes.push_back(vm_no);
            continue;
        }
        /* only care about checking if we need to make replicas, then continue */
        else if ((currEntry == nullptr) && ((status == FAILED) || (status == LEFT))) {
            failedNodes.push_back(vm_no);
            continue;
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
                // fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status],_machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
                // fd_logger->flush();
                failedNodes.push_back(vm_no);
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
                // fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status], _machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            }

            break;
        case RUNNING:

            /* only merge if our entry is running and the other heart beat is more fresh */
            if ((currEntry->status == RUNNING) && (other_heartbeat > currEntry->heartbeat)) {
                currEntry->heartbeat = other_heartbeat;
                currEntry->curr_time = chrono::steady_clock::now();
                timestamp_str = ctime(&currEntry->init_time);
                // fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[status],_machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            }

            break;
        case LEFT:
            /* node has left and wasn't marked failed */
            /* does not enter if node was already failed, means left message came too late */
            if ((currEntry->status != FAILED) && (currEntry->status != LEFT)) {
                currEntry->status = LEFT;
                currEntry->curr_time = chrono::steady_clock::now();
                timestamp_str = ctime(&currEntry->init_time);
                // fd_logger->info("UPDATE/{} On [machine {}] Update [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}",STATUS_NAMES[status], _machine_no, vm_no, other_heartbeat, inc_num, timestamp_str.c_str());
            }

            failedNodes.push_back(vm_no);

            break;
        }

    }

    /* release ML sem */
    sem_post(&_ML_sem);

    /* send node failures/leaves to leader side (if this vm is the leader) so that it can deal with replication */
    if ((_machine_no == _leader_no) && (failedNodes.size() > 0)) {
        auto fn = bind(mem_fn(&SDFSClass::_on_node_failures), this, failedNodes);
        _thread_pool->QueueJob(fn);
    }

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
void SDFSClass::_handle_alive(faultdetection::MemberList rec_proto) {

    int inc_num = rec_proto.inc_num();
    time_t init_time = rec_proto.init_time();
    int vm_no = rec_proto.vm_port() >> 16;
    int sender_no = rec_proto.vm_port() & 0x0000FFFF;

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
void SDFSClass::_handle_introduce(faultdetection::MemberList rec_proto) {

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
    // fd_logger->info("ADD/{} On [machine {}] Add [machine {}] from ML | heartbeat{} | Inc# {} | Init Time {}", STATUS_NAMES[RUNNING], _machine_no, vm_no, 0, 0, timestamp_str.c_str());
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
    if (sendto(_out_udp_sock_fd, ml_udp.c_str(), ml_udp.length(), MSG_CONFIRM, (const struct sockaddr *) &entry_servaddr, sizeof(entry_servaddr)) >= 0) {
        // sem_wait(&_bw_sem);
        // _bytes_used += ml_udp.length();
        // sem_post(&_bw_sem);
    }

    // fd_logger->info("SEND/INTRO_ML On [machine {}] Sent To [machine {}] Replying with membership list to newly joined node", _machine_no, vm_no); 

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
void SDFSClass::_handle_removed(faultdetection::MemberList rec_proto) {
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
    void* context -- context ptr that points to this SDFSClass instance
Outputs:
    None
Returns:
    0 -- thread has terminated
Effects:
    Creates timer that emits SIGALRM every Tgossip intervals
    Sends messages over udp socket 
    Acquires and releases ML semaphore
*/
void* SDFSClass::_thread_out(void* context) {

    /* convert arg to object instance */
    SDFSClass* obj_inst = (SDFSClass*)context;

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
            suspiciousTarget = obj_inst->_random_suspicious_target();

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
            if (sendto(obj_inst->_out_udp_sock_fd, send_udp_str.c_str(), send_udp_str.length(), MSG_CONFIRM, (const struct sockaddr *) &gossipTarget->entry_servaddr, sizeof(gossipTarget->entry_servaddr)) >= 0) {
                sem_wait(&obj_inst->_bw_sem);
                obj_inst->_bytes_used += send_udp_str.length();
                sem_post(&obj_inst->_bw_sem);
            }
            // obj_inst->fd_logger->info("SEND/ML On [machine {}] Sent To [machine {}] which is a RUNNING target", obj_inst->_machine_no, gossipTarget->machine_no);

            /* send message to suspicious target */
            if (suspiciousTarget != nullptr) {
                if (sendto(obj_inst->_out_udp_sock_fd, send_udp_str.c_str(), send_udp_str.length(), MSG_CONFIRM, (const struct sockaddr *) &suspiciousTarget->entry_servaddr, sizeof(suspiciousTarget->entry_servaddr)) >= 0){
                    sem_wait(&obj_inst->_bw_sem);
                    obj_inst->_bytes_used += send_udp_str.length();
                    sem_post(&obj_inst->_bw_sem);
                }
                // obj_inst->fd_logger->info("SEND/ML On [machine {}] Sent To [machine {}] which is a SUSPICIOUS target", obj_inst->_machine_no, suspiciousTarget->machine_no);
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
    void* context -- context ptr that points to this SDFSClass instance
Outputs:
    None
Returns:
    0 -- thread has terminated
Effects:
    Receives messages over udp socket 
    Acquires and releases ML semaphore
*/
void* SDFSClass::_thread_in(void* context) { 

    /* convert arg to object instance */
    SDFSClass* obj_inst = (SDFSClass*)context;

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
        n = recvfrom(obj_inst->_in_udp_sock_fd, (char *)buffer, 1024, MSG_WAITALL, ( struct sockaddr *) &cliaddr, &len);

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
        // int rand_drop = rand() % 100;
        // if (rand_drop < obj_inst->_drop_rate) {
        //     continue;
        // }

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
string SDFSClass::list_mem() {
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
string SDFSClass::list_self() {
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
string SDFSClass::list_mode() {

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

    string ret_string = buffer.str();

    return ret_string;

}

void SDFSClass::_tstp_handler(int sig_num) {
    printf("Node marked failed by another member, crashing application\n");
    signal(SIGTSTP, SIG_DFL);
    raise(SIGTSTP);
    exit(sig_num);
}