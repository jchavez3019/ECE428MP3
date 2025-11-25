#include "sdfs_class.hpp"

// int SDFSClass::_redirect_put(string & sdfsfilename, int client_vm) {
int SDFSClass::_redirect_put(int new_socket, int filename_size, int filedata_size) {

    /* read the filename */
    string sdfsfilename(filename_size, '\n'); // init empty string
    int bytesRead;
    bytesRead = read(new_socket, &sdfsfilename[0], filename_size);

    /* read the client_vm that requested the put */
    int client_vm;
    bytesRead = read(new_socket, &client_vm, filedata_size);

    /* close the connection */
    close(new_socket);

    fd_logger->info("PUT: Leader is starting _redirect put with request from client {} for sdfs file {} | excess: filename_size {}, filedata_size {}", client_vm, sdfsfilename, filename_size, filedata_size);
    fd_logger->flush();
    

    FileInfoEntry_t* currFileInfoEntry;
    int file_owner;
    int file_owner_idx;

    /* figure out who the file owner would be if the file does not exist */
    int snapshot_size;
    int* alive_vms;
    bool found_owner = false;
    unsigned int hash_no = _hash(sdfsfilename, 10);
    snapshot_size = _get_alive_snapshot(&alive_vms);
    printf("Returned from <_get_alive_snapshot> with snapshot size %d and hashno %d\n", snapshot_size, hash_no);
    /* iterate through VMs that are alive VMs*/
    for (int i = 0; i < snapshot_size; i++) {
        if (alive_vms[i] >= hash_no) {
            found_owner = true;
            file_owner = alive_vms[i];
            file_owner_idx = i;
            break;
        }
    }
    if (!found_owner) {
        file_owner = alive_vms[0];
        file_owner_idx = 0;
    }

    printf("Approximated file owner to be %d if file does not exist\n", file_owner);

    /* if the file does not exist in the sdfs, we must create it */
    sem_wait(&_file_map_sem);

    /* sdfs file not in the map */
    if (!_file_map->count(sdfsfilename)) {
        currFileInfoEntry = new FileInfoEntry_t();
        (*_file_map)[sdfsfilename] = currFileInfoEntry;

        /* assign file owner */
        currFileInfoEntry->fileOwnership[0] = file_owner;

        // add the filename
        currFileInfoEntry->fileName = sdfsfilename;

        fd_logger->info("PUT: sdfs filename {} does not exist, assigning vm {} as the file owner", sdfsfilename, file_owner);
        fd_logger->info("BEGIN_INSERT: This file does not exist sdfs filename {} does not exist, assigning vm {} as the file owner", sdfsfilename, file_owner);
        fd_logger->flush();
        /* use snapshot of working VM's and assign the file to appropiate replicas */
        if (snapshot_size > 1) {
            int replica_idx = 1;
            vector<int> replica_nos;
            for (int i = (file_owner_idx + 1) % snapshot_size; i != file_owner_idx; i = (i + 1) % snapshot_size) {
                replica_nos.push_back(alive_vms[i]);
                currFileInfoEntry->fileOwnership[replica_idx] = alive_vms[i];
                replica_idx++;
                fd_logger->info("PUT: sdfs filename {} replica assigned to vm", sdfsfilename, alive_vms[i]);
                fd_logger->flush();

                /* check if replica idx is out of bound */
                if (replica_idx >= 4) 
                    break;
            }

        }

        /* cannot tell file owner to give replicas at this point because it must first get the file from the client */

    }
    /* sdfs file in the map */
    else {
        /* retrive file owner */
        currFileInfoEntry = (*_file_map)[sdfsfilename];
        file_owner = currFileInfoEntry->fileOwnership[0];
        fd_logger->info("PUT: sdfs filename {} exists and owner is {}; file will be overwritten in this request", sdfsfilename, file_owner);
        fd_logger->info("BEGIN_UPDATE:File is in map sdfs filename {} exists and owner is {}; file will be overwritten in this request", sdfsfilename, file_owner);
        fd_logger->flush();
    }




    /* assign the job if we can */
    if (currFileInfoEntry->c_o1 == 'I' && currFileInfoEntry->c_o2 == 'I') {
        currFileInfoEntry->vm_no_1 = file_owner;
        currFileInfoEntry->c_o1 = 'W';
        currFileInfoEntry->status1 = new PutStatus();

        fd_logger->info("PUT: sdfs filename {} can be assigned, giving job to client {} with message 'redirect_put'", sdfsfilename, file_owner);
        fd_logger->flush();

        /* form a tcp connection to send the assigned job to the vm that owns the file */
        _send_assigned_job(redirect_put, file_owner, client_vm, sdfsfilename);
    }
    /* put the job into the write queue with necessary information about the job */
    else {
        fd_logger->info("PUT: sdfs filename {} cannot be assigned at the moment, will be queued instead", sdfsfilename);
        fd_logger->flush();
        QueueObject_t* newWriteJob = new QueueObject(client_vm, 'W');
        _append_job_to_queue(&currFileInfoEntry->wq, newWriteJob);
    }

    sem_post(&_file_map_sem);

    delete [] alive_vms;

    fd_logger->info("PUT: Left <_redirect_put> function on leader");
    fd_logger->flush();

    return 0;
}

/*
Description:
    leader handle user vm request for all file information
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::_handle_ls(int new_socket, uint32_t filename_size, uint64_t filedata_size){
    int ignore_bytes;
    int fileExists = 1;

    /* recieve filename */
    string sdfsfilename(filename_size, '\n');
    string star = "*";
    ignore_bytes = read(new_socket, &sdfsfilename[0], filename_size);

    sem_wait(&_file_map_sem);

    /* iterate through entire filemap and return all files */
    if (sdfsfilename == star) {
        // Open a file in writing mode
        time_t ltime = time(nullptr); /* calendar time */
        stringstream file_path_buffer;
        file_path_buffer << "../../sdfstempfiles/" << ltime << "_lsrequest.txt";
        string file_destination = file_path_buffer.str();
        FILE *fptr = fopen(file_destination.c_str(), "w+"); 
        for (auto i = _file_map->begin(); i != _file_map->end(); i++) {
            stringstream buffer;
            buffer << i->first << " | ";
            for (int k = 0; k < 4; k++) {
                buffer << i->second->fileOwnership[k] << " , ";
            }
            buffer << endl;
            fprintf(fptr, "%s", buffer.str().c_str()); // write entry to file
        }

        /* get the file size */
        fseek(fptr, 0, SEEK_END); // seek to end of file
        uint64_t ls_file_size = ftell(fptr);
        fseek(fptr, 0, SEEK_SET);

        /* send the tcp header back over tcp */
        tcp_message_header_t tcp_msg_hdr;
        tcp_msg_hdr.header = send_list;
        tcp_msg_hdr.filename_size = sizeof(fileExists);
        tcp_msg_hdr.filedata_size = ls_file_size;

        if (send(new_socket, &tcp_msg_hdr, sizeof(tcp_msg_hdr), 0) < 0) {
            perror("ERROR: Could not send back ls *\n");
            close(new_socket);
            fclose(fptr);
            sem_post(&_file_map_sem);
            return -1;
        }

        /* send ls does exist status */
        if (send(new_socket, &fileExists, sizeof(fileExists), 0) < 0) {
            perror("ERROR: Could not send back ls *\n");
            close(new_socket);
            fclose(fptr);
            sem_post(&_file_map_sem);
            return -1;
        }
        
        /* send file contents over */
        char sendBuf[MSS];
        int bytesRead;
        while((bytesRead = fread(sendBuf, sizeof(char), MSS, fptr)) > 0){

            if(send(new_socket, sendBuf, bytesRead, 0) < 0) {
                perror("ERROR: Send failed midway through file send from client\n");
                fclose(fptr);
                close(new_socket);
                sem_post(&_file_map_sem);
                return -1;
            }
        }

        fclose(fptr);

        printf("HANDLE_LS: Leader handled request of * using temp file %s with size %ld\n", file_destination.c_str(), ls_file_size);
        
    }
    /* return only the specified file */
    else {

        /* file does not exist */
        if (!_file_map->count(sdfsfilename)) {
            fileExists = 0;
            /* send the tcp header back over tcp */
            tcp_message_header_t tcp_msg_hdr;
            tcp_msg_hdr.header = send_list;
            tcp_msg_hdr.filename_size = sizeof(fileExists);

            if (send(new_socket, &tcp_msg_hdr, sizeof(tcp_msg_hdr), 0) < 0) {
                perror("ERROR: Could not send back ls *\n");
                close(new_socket);
                sem_post(&_file_map_sem);
                return -1;
            }

            /* send ls does not exist status */
            if (send(new_socket, &fileExists, sizeof(fileExists), 0) < 0) {
                perror("ERROR: Could not send back ls *\n");
                close(new_socket);
                sem_post(&_file_map_sem);
                return -1;
            }
            printf("HANDLE_LS: sfds file does not exist, leader will let client know\n");
        }
        /* file does exist, send back its results */
        else {
            int* fileOwnership = (*_file_map)[sdfsfilename]->fileOwnership;
            stringstream result_stream;
            result_stream << sdfsfilename << " | ";
            for (int i = 0; i < 4; i++) {
                result_stream << fileOwnership[i] << " , ";
            }
            result_stream << endl;
            string ls_result = result_stream.str();

            /* send the tcp header back over tcp */
            tcp_message_header_t tcp_msg_hdr;
            tcp_msg_hdr.header = send_list;
            tcp_msg_hdr.filename_size = sizeof(fileExists);
            tcp_msg_hdr.filedata_size = ls_result.length();

            if (send(new_socket, &tcp_msg_hdr, sizeof(tcp_msg_hdr), 0) < 0) {
                perror("ERROR: Could not send back ls *\n");
                close(new_socket);
                sem_post(&_file_map_sem);
                return -1;
            }

            /* send ls does exist status */
            if (send(new_socket, &fileExists, sizeof(fileExists), 0) < 0) {
                perror("ERROR: Could not send back ls *\n");
                close(new_socket);
                sem_post(&_file_map_sem);
                return -1;
            }

            /* send ls result */
            if (send(new_socket, ls_result.c_str(), ls_result.length(), 0) < 0) {
                perror("ERROR: Could not send back ls *\n");
                close(new_socket);
                sem_post(&_file_map_sem);
                return -1;
            }

            printf("HANDLE_LS: Leader handling ls for file %s, returning status %d with filesize %ld\n", sdfsfilename.c_str(), fileExists, ls_result.length());
        }

    }

    sem_post(&_file_map_sem);

    close(new_socket);

    return 0;
    

}


// receive the user get request and redirect to target vm(file owner or file replica)
int SDFSClass::_redirect_get(int new_socket, int filename_size, int filedata_size) {

    /* read the filename */
    string sdfsfilename(filename_size, ' '); // init empty string
    int bytesRead;
    bytesRead = read(new_socket, &sdfsfilename[0], filename_size);

    /* read the client_vm that requested the get */
    int client_vm;
    bytesRead = read(new_socket, &client_vm, filedata_size);

    bool ifFulfill = false;
    FileInfoEntry_t* currFileInfoEntry;

    sem_wait(&_file_map_sem);
    // check whether the file user request exist
    if(_file_map->count(sdfsfilename)){

        currFileInfoEntry = (*_file_map)[sdfsfilename]; 
        // check the write job queue for delete request
        QueueObject_t* currWQ = currFileInfoEntry->wq;
        ifFulfill = true;
        while(currWQ!=nullptr){
            // if there is any one Delete in write queue at this time, we say leader cannot handle the get request
            if(currWQ->operation=='D'){
                ifFulfill = false;
                break;
            }
            currWQ = currWQ->next;
        }
        // then check the delete status for op1
        if(currFileInfoEntry->c_o1=='W'&&((PutStatus_t*)(currFileInfoEntry->status1))->isDelete)
            ifFulfill = false;
    }
    
    if(send(new_socket,&ifFulfill,sizeof(ifFulfill),0)<0){
        perror("leader in redirect_get send fulfill request tcp message error\n");
    }
    
    /* close the connection after telling whether can fulfill the get request */
    close(new_socket);

    // file don't exist in leader's map or there is any delete in write queue, directly return
    if(!ifFulfill){
        fd_logger->info("GET: Leader cannot fulfill the request from client {} for sdfs file {}", client_vm, sdfsfilename);
        fd_logger->flush();
        sem_post(&_file_map_sem);
        return 0;
    }

    fd_logger->info("GET: Leader is starting _redirect get with request from client {} for sdfs file {} | excess: filename_size {}, filedata_size {}", client_vm, sdfsfilename, filename_size, filedata_size);
    fd_logger->flush();

    // the sdfsfile is being writing or (two vms and reading now), add get request to the job queue
    if(currFileInfoEntry->c_o1 == 'W' || (currFileInfoEntry->c_o1 == 'R' && currFileInfoEntry->c_o2 == 'R')){
        fd_logger->info("GET: sdfs filename {} cannot be assigned at the moment, will be queued instead", sdfsfilename);
        fd_logger->flush(); 

        QueueObject_t* newReadJob = new QueueObject(client_vm, 'R');
        _append_job_to_queue(&currFileInfoEntry->rq, newReadJob);
    }
    // can assign the job right now
    else {
        // check which vm can fulfill this read request
        int assign_get_vm;
        if(currFileInfoEntry->c_o1 == 'I'){
            // assign the job to fileowner
            assign_get_vm = currFileInfoEntry->fileOwnership[0];
            currFileInfoEntry->c_o1 = 'R';
            currFileInfoEntry->vm_no_1 = assign_get_vm;
            currFileInfoEntry->status1 = new GetStatus();
        }else{
            // assign the job to o2 and second free vm(replica)
            assign_get_vm = currFileInfoEntry->fileOwnership[1];
            currFileInfoEntry->c_o2 = 'R';
            currFileInfoEntry->vm_no_2 = assign_get_vm;
            currFileInfoEntry->status2 = new GetStatus();
        }

        // form a tcp connection to send the assigned job to the vm
        _send_assigned_job(redirect_get, assign_get_vm, client_vm, sdfsfilename, false);

        fd_logger->info("GET: sdfs filename {} can be assigned, giving job to client {} with message 'redirect_get'", sdfsfilename, client_vm);
        fd_logger->flush();
    }
    sem_post(&_file_map_sem);

    return 0;
}

int SDFSClass::_redirect_delete(int new_socket, int filename_size) {

    return 0;
}

int SDFSClass::_init_as_leader() {

    fd_logger->info("INITIALIZATION: Entered init_as_leader function");
    fd_logger->flush();

    /* initialize map */
    _file_map = new unordered_map<string, FileInfoEntry_t*>();

    /* get a snapshot of all the VMs that are working correctly */
    _functional_size = _get_alive_snapshot(&_functional_vm_snapshot);
    _functional_vm_response = new bool[_functional_size];

    fd_logger->info("INITIALIZATION: Created empty file map, beginning to fill it\n");
    fd_logger->flush();

    /* find out the range of files this VM will own */
    vector<bool> file_ownership;
    if (_functional_size > 1) {
        int my_vm_idx;
        for (int i = 0; i < _functional_size; i++) {
            if (_functional_vm_snapshot[i] == _machine_no) {
                my_vm_idx = i;
                break;
            }
        }

        /* iterate through all files the leader will own (recall vms are numbered 1-10, not 0-9)*/
        int stop_vm = _functional_vm_snapshot[(my_vm_idx - 1 + _functional_size) % _functional_size];
        for (int i = _machine_no; i != stop_vm; i = (i - 1 + 11) % 11) {

            /* vm number cannot be 0 */
            if (i == 0)
                continue;

            /* this vm will own files that hash to VM i*/
            file_ownership.push_back(i);
            fd_logger->info("INITIALIZATION: Leader will own files hashing to vm {}", i);

        }
    }
    fd_logger->flush();
    

    /* wait on this machine for all the jobs to be done */
    while (_thread_pool->busy()) {}

    /* fill the map from this VM */
    string path = "../../sdfsfiles/";
    stringstream buffer;
    for (const auto & entry : fs::directory_iterator(path)) {
        buffer << entry.path();

        string temp = buffer.str();
        /* remove quotation at beginning and end */
        string temp_trimmed = temp.substr(1, temp.length() - 2);
        string file_name = temp_trimmed.erase(0, path.length());
        fd_logger->info("INITIALIZATION: Storing file {} into the map", file_name);
        /* make sure the file does not exist for some reason */
        if (_file_map->count(file_name)) {
            perror("Duplicate file from init_as_leader detected");
        } 
        /* this VM owns every file */
        else if (_functional_size == 1) {

            FileInfoEntry_t* currFileInfoEntry = new FileInfoEntry_t();
            (*_file_map)[file_name] = currFileInfoEntry;
            currFileInfoEntry->fileName = file_name;
            currFileInfoEntry->fileOwnership[0] = _machine_no;
        }
        /* this vm may or may not own the file, thus needs to check properly */
        else {
            FileInfoEntry_t* currFileInfoEntry = new FileInfoEntry_t();
            currFileInfoEntry->fileName = file_name;
            (*_file_map)[file_name] = currFileInfoEntry;

            /* check to see if this vm owns the file */
            unsigned int _hash_no = _hash(file_name, 10);
            bool owns_file = false;
            for (int i = 0; i < file_ownership.size(); i++) {
                if (file_ownership[i] == _hash_no) {
                    owns_file = true;
                    break;
                }
            }

            /* this vm owns the file */
            if (owns_file) {
                currFileInfoEntry->fileOwnership[1] = _machine_no;
            }
            /* another vm owns the file */
            else {
                currFileInfoEntry->fileOwnership[0] = _machine_no;
            }

        }
        
        buffer.str(""); // clear buffer 
    }

    fd_logger->info("INITIALIZIATION: Parsed files, now requesting store from other VMs");

    /* start jobs asking for file information once other VMs are done with their jobs */
    // for (int i = 0; i < _functional_size; i++) {

    //     int curr_vm_target = _functional_vm_snapshot[i];
    //     if (curr_vm_target == _machine_no) {
    //         continue;
    //     }
    //     auto fn = bind(mem_fn(&SDFSClass::_ask_vm_store), this, curr_vm_target);
    //     _thread_pool->QueueJob(fn);
    // }

    fd_logger->info("INITIALIZATION: Finished sending requests for stores; done with leader initialization");
    fd_logger->flush();
    
    return 0;
}

/* asks a vm to give its store of files after all of its jobs/tasks have ended */
void SDFSClass::_ask_vm_store(int target_vm) {

    /* form tcp connection */
    int client_fd;
    if (_form_outgoing_tcp_connection(target_vm, client_fd) < 0) {
        perror("Error forming outgoing tcp connection in _ask_vm_store");
        return;
    }

    /* send message header */
    tcp_message_header_t msg_hdr(new_leader_send_store, 0, 0);

    if (send(client_fd, &msg_hdr, sizeof(msg_hdr), 0) < 0) {
        perror("Error sending outgoing data in _ask_vm_store");
        return;
    }

    /* close tcp connection */
    close(client_fd);
}

/* to be called when a node joins and we are the leader */
/* iterate through the file map and try to assign these new nodes some replicas */
void SDFSClass::_on_node_join(int vm_no) {

    int currNewlyJoinedNode = vm_no; // variable name change

    fd_logger->info("NEW NODE JOIN: <_on_node_join> will try to assign replicas to newly found nodes with first entry {}", currNewlyJoinedNode);
    fd_logger->flush();

    sem_wait(&_file_map_sem);

    /* iterate through the newly joined nodes */
    FileInfoEntry_t* currFileEntry;
    bool assignedReplica;
    int fileOwner;

    /* iterate through the entire file map */
    for (auto i = _file_map->begin(); i != _file_map->end(); i++) {

        /* find the file owner and current replicas of the current file */
        currFileEntry = i->second;
        assignedReplica = false;
        fileOwner = currFileEntry->fileOwnership[0];
        string sdfsfilename = i->first;
        for (int k = 1; k < 4; k++) {

            /* file does not have enough reiplicas */
            if (currFileEntry->fileOwnership[k] == currNewlyJoinedNode) {
                currFileEntry->fileOwnership[k] = currNewlyJoinedNode;
                assignedReplica = true;
                fd_logger->info("NEW NODE JOIN: (WARNING) This file already has the new node as an assigned replica; {} will be assigned replica from fileowner {} for file {}; file now has replicas {} {} {} {}", currNewlyJoinedNode, fileOwner, sdfsfilename, currFileEntry->fileOwnership[0], currFileEntry->fileOwnership[1], currFileEntry->fileOwnership[2], currFileEntry->fileOwnership[3]);
                break;
            }

            /* file does not have enough reiplicas */
            if (currFileEntry->fileOwnership[k] == 0) {
                currFileEntry->fileOwnership[k] = currNewlyJoinedNode;
                assignedReplica = true;
                fd_logger->info("NEW NODE JOIN: New node {} will be assigned replica from fileowner {} for file {}; file now has replicas {} {} {} {}", currNewlyJoinedNode, fileOwner, sdfsfilename, currFileEntry->fileOwnership[0], currFileEntry->fileOwnership[1], currFileEntry->fileOwnership[2], currFileEntry->fileOwnership[3]);
                break;
            }

        }

        /* tell file owner to send replica to this new vm if this file does not have enough replicas */
        if (assignedReplica) {
            printf("On Node Join, file owner %d must send file %s to vm %d\n", fileOwner, sdfsfilename.c_str(), currNewlyJoinedNode);
            _request_duplication(sdfsfilename, fileOwner, &currNewlyJoinedNode, 1);
        }

    }

    sem_post(&_file_map_sem);

    fd_logger->flush();

    return;
}

/* this includes node leaves and failures */
void SDFSClass::_on_node_failures(vector<int> nodeFailures) {

    /* get a snapshot of VM's that are alive */
    int* aliveVMs;
    int numAliveVMs = _get_alive_snapshot(&aliveVMs);
    PutStatus_t* wjob1;

    printf("ON_NODE_FAILURE: Beginning of call with alive snapshot of | ");
    for (int i = 0; i < numAliveVMs; i++) {
        printf("%d, ", aliveVMs[i]);
    }
    printf("\n");

    sem_wait(&_file_map_sem);

    /* iterate through every node that failed */
    for (int n = 0; n < nodeFailures.size(); n++) {

        int currFailedNode = nodeFailures[n];

        printf("ON_NODE_FAILURE: Leader currently dealing with failure of vm %d\n", currFailedNode);

        /* iterate through the entire file map */
        for (auto i = _file_map->begin(); i != _file_map->end(); i++) {

            string currSDFSFile = i->first;
            FileInfoEntry_t* currFileEntry = i->second;
            int* fileOwnership = currFileEntry->fileOwnership;
            int nodeOwnershipIdx = -1;

            wjob1 = (PutStatus_t*)(currFileEntry->status1);

            /* find what idx the failed vm was in the fileOwnership list if it was */
            for (int k = 0; k < 4; k++) {
                if (fileOwnership[k] == currFailedNode) {
                    nodeOwnershipIdx = k;
                    break;
                }
            }

            /* mark the replica spot as empty */
            if (nodeOwnershipIdx > -1)
                fileOwnership[nodeOwnershipIdx] = 0;

            printf("ON_NODE_FAILURE: for file %s, nodeOwnershipIdx is %d\n", currSDFSFile.c_str(), nodeOwnershipIdx);

            /* remove any jobs in the read queue whose client is the failed VM */
            printf("ON_NODE_FAILURE: Deleting read queue entries for file %s and vm %d\n", currSDFSFile.c_str(), currFailedNode);
            _remove_item_from_queue(&currFileEntry->rq, currFailedNode); // MUST IMPLEMENT

            /* remove any jobs in the write queue whose client is the failed VM */
            printf("ON_NODE_FAILURE: Deleting write queue entries for file %s and vm %d\n", currSDFSFile.c_str(), currFailedNode);
            _remove_item_from_queue(&currFileEntry->wq, currFailedNode); // MUST IMPLEMENT
            printf("ON_NODE_FAILURE: Done deleting queue entries\n");

            /* for a current write job, check if the file owner failed and it didn't finish its redirect put */
            if ((currFileEntry->c_o1 == 'W') && (nodeOwnershipIdx == 0) && (wjob1->job_status[0] == false)) {

                printf("ON_NODE_FAILURE: for a current write job, check if the file owner failed and it didn't finish its redirect put | File %s, vm %d", currSDFSFile.c_str(), currFailedNode);

                /* let the job fail and set back to idle */
                currFileEntry->c_o1 = 'I';
                currFileEntry->vm_no_1 = 0;
                delete (PutStatus_t*)(currFileEntry->status1);

                /* shift replicas to the left */
                if (!_shift_ownership_left(fileOwnership)) { // MUST IMPLEMENT 
                    perror("FATAL ERROR: NODE THAT FAILED WAS THE LAST REPLICA\n");
                }

                /* find if a vm can be assigned to a replica's spot */
                int newlyAssignedIdx = _assign_new_replica(fileOwnership ,aliveVMs, numAliveVMs, currSDFSFile); // MUST IMPLEMENT

                /* if was able to assign new replica, give new file owner the duplication command */
                if (newlyAssignedIdx > -1) {
                    fd_logger->info("BEGIN_FAILURE_REPLICATION: Starting for file {}", currSDFSFile);
                    fd_logger->flush();
                    vector<int>toReceiveReplicas;
                    for (int i = 1; i < 4; i++) {
                        if (fileOwnership[i] != 0) {
                            toReceiveReplicas.push_back(fileOwnership[i]);
                        }
                    }
                    _request_duplication(currSDFSFile, fileOwnership[0], &toReceiveReplicas[0], toReceiveReplicas.size());
                }

                /* queue next job */
                _queue_next_job(currFileEntry);
            }
            /* for a current write job, the vm was a replica */
            else if ((currFileEntry->c_o1 == 'W') && (nodeOwnershipIdx > 0)) {

                printf("ON_NODE_FAILURE: for a current write job, the vm was a replica | File %s, vm %d", currSDFSFile.c_str(), currFailedNode);

                /* find if a vm can be assigned to the last replica's spot */
                int newlyAssignedIdx = _assign_new_replica(fileOwnership ,aliveVMs, numAliveVMs, currSDFSFile); // MUST IMPLEMENT

                /* if was able to assign new replica, give file owner the duplication command */
                if (newlyAssignedIdx > -1) {
                    _request_duplication(currSDFSFile, fileOwnership[0], &fileOwnership[newlyAssignedIdx], 1);
                    wjob1->job_status[nodeOwnershipIdx] = false;
                }
                /* if not, set status to true since the put needs to complete */
                else {
                    wjob1->job_status[nodeOwnershipIdx] = true;

                    /* check if setting this status wrapped up the job */
                    bool jobFinished = true;
                    for (int k = 0; k < 4; k++) {
                        if (wjob1->job_status[nodeOwnershipIdx] == 0) {
                            jobFinished = false;
                            break;
                        }
                    }
                    
                    /* if job finished, clean up the put job and assign the next job */
                    if (jobFinished) {
                        currFileEntry->c_o1 = 'I';
                        currFileEntry->vm_no_1 = 0;
                        delete (PutStatus_t*)(currFileEntry->status1);
                        _queue_next_job(currFileEntry);
                    }
                }
            }
            /* for a current read job, the failed vm was handling the job */
            else if ((currFileEntry->c_o1 == 'R' && currFileEntry->vm_no_1 == currFailedNode) || (currFileEntry->c_o2 == 'R' && currFileEntry->vm_no_2 == currFailedNode)) {

                printf("ON_NODE_FAILURE: for a current read job, the failed vm was handling the job | File %s, vm %d", currSDFSFile.c_str(), currFailedNode);
                
                /* clean up the job */
                if (currFileEntry->vm_no_1 == currFailedNode) {
                    currFileEntry->vm_no_1 = 0;
                    currFileEntry->c_o1 = 'I';
                    delete (GetStatus_t*)(currFileEntry->status1);
                }
                else {
                    currFileEntry->vm_no_2 = 0;
                    currFileEntry->c_o2 = 'I';
                    delete (GetStatus_t*)(currFileEntry->status2);
                }

                /* if was file owner, left shift */
                if (nodeOwnershipIdx == 0) {
                    if (!_shift_ownership_left(fileOwnership)) { // MUST IMPLEMENT 
                        perror("FATAL ERROR: NODE THAT FAILED WAS THE LAST REPLICA\n");
                    }
                }

                /* find if a vm can be assigned to a replica's spot */
                int newlyAssignedIdx = _assign_new_replica(fileOwnership ,aliveVMs, numAliveVMs, currSDFSFile); // MUST IMPLEMENT

                /* if was able to assign new replica, give new file owner the duplication command */
                if (newlyAssignedIdx > -1) {
                    fd_logger->info("BEGIN_FAILURE_REPLICATION: Starting for file {}", currSDFSFile);
                    fd_logger->flush();
                    vector<int>toReceiveReplicas;
                    for (int i = 1; i < 4; i++) {
                        if (fileOwnership[i] != 0) {
                            toReceiveReplicas.push_back(fileOwnership[i]);
                        }
                    }
                    _request_duplication(currSDFSFile, fileOwnership[0], &toReceiveReplicas[0], toReceiveReplicas.size());
                }

                /* queue next job */
                _queue_next_job(currFileEntry);
            }
            /* no current job operation on the file but the node that failed was the owner or a replica */
            else if (nodeOwnershipIdx > -1) {

                printf("ON_NODE_FAILURE: no current job operation on the file but the node that failed was the owner or a replica | File %s, vm %d", currSDFSFile.c_str(), currFailedNode);

                /* if was file owner, left shift */
                if (nodeOwnershipIdx == 0) {
                    if (!_shift_ownership_left(fileOwnership)) { // MUST IMPLEMENT 
                        perror("FATAL ERROR: NODE THAT FAILED WAS THE LAST REPLICA\n");
                    }
                }

                /* find if a vm can be assigned to a replica's spot */
                int newlyAssignedIdx = _assign_new_replica(fileOwnership ,aliveVMs, numAliveVMs, currSDFSFile); // MUST IMPLEMENT

                printf("ON_NODE_FAILURE: Newly assigned idx %d for vm %d, fileowner %d\n", newlyAssignedIdx, fileOwnership[0], fileOwnership[newlyAssignedIdx]);
                /* if was able to assign new replica, give new file owner the duplication command */
                if (newlyAssignedIdx > -1) {
                    fd_logger->info("BEGIN_FAILURE_REPLICATION: Starting for file {}", currSDFSFile);
                    fd_logger->flush();
                    vector<int>toReceiveReplicas;
                    for (int i = 1; i < 4; i++) {
                        if (fileOwnership[i] != 0) {
                            toReceiveReplicas.push_back(fileOwnership[i]);
                        }
                    }
                    _request_duplication(currSDFSFile, fileOwnership[0], &toReceiveReplicas[0], toReceiveReplicas.size());
                }
            }

        }
    }

    sem_post(&_file_map_sem);

    delete [] aliveVMs;

    return;

}

int SDFSClass::_assign_new_replica(int* fileOwnership ,int* aliveVMs, int aliveVMs_size, string filename) {
    int newlyAssignedIdx = -1;
    int assignedVM = 0;

    /* find all candidates */
    vector<int> candidates;
    bool isCandidate;
    int currCandidate;
    for (int i = 0; i < aliveVMs_size; i++) {
        isCandidate = true;
        currCandidate = aliveVMs[i];
        for (int k = 0; k < 4; k++) {

            /* entry is not assigned */
            if (fileOwnership[k] == 0)
                continue;
            
            /* alive VM already assigned to file */
            if (fileOwnership[k] == currCandidate) {
                isCandidate = false;
                break;
            }
        }   
        if (isCandidate) {
            candidates.push_back(currCandidate);
        }
    }

    /* found no candidates */
    if (candidates.size() == 0)
        return -1;

    /* find candidate whose hash_no is equal or greater */
    unsigned int hash_no = _hash(filename, 10);
    for (int i = 0; i < candidates.size(); i++) {
        if (candidates[i] >= hash_no) {
            assignedVM = candidates[i];
            break;
        }
    }

    /* if vm not found that is greater than or equal to hash no, assign first candidate */
    if (assignedVM == 0) {
        assignedVM = candidates[0];
    }

    /* find vm 0 spot to replace */
    for (int i = 0; i < 4; i++) {
        if (fileOwnership[i] == 0) {
            fileOwnership[i] = assignedVM;
            newlyAssignedIdx = i;
            break;
        }
    }


    return newlyAssignedIdx;
}

/* returns true if first element is non zero, else returns false */
bool SDFSClass::_shift_ownership_left(int* fileOwnership) {

    fileOwnership[0] = 0;
    bool existsReplica = false;

    /* check if a replica exists in the list */
    for (int i = 1; i < 4; i++) {
        if (fileOwnership[i] > 0) {
            existsReplica = true;
            break;
        }
    }

    if (existsReplica) {
        /* shift replicas to the left until the first index is non zero */
        do {
            for (int i = 0; i < 3; i++) {
                fileOwnership[i] = fileOwnership[i + 1];
            }
        } while (fileOwnership[0] == 0);

        return true;
    }

    return false;

}

void SDFSClass::_remove_item_from_queue(QueueObject_t** root, int vm_no) {

    QueueObject_t* currNode = *root;

    /* check if given nullptr */
    if (currNode == nullptr) {
        printf("<_remove_item_from_queue> Queue was empty, returning\n");
        return;
    }

    /* delete nodes at front of queue that meet condition */
    QueueObject_t* nextNode;
    while (currNode != nullptr) {
        if (currNode->client_vm == vm_no) {
            nextNode = currNode->next;
            delete currNode;
            currNode = nextNode;
            continue;
        }

        break;
    }

    /* currNode is nullptr, queue is now empty */
    if (currNode == nullptr) {
        *root = nullptr;
        return;
    }

    *root = currNode; // update root to new start of queue
    QueueObject_t* prevNode = currNode;
    QueueObject_t* temp;
    currNode = currNode->next;
    while (currNode != nullptr) {

        /* delete current node and update list around it */
        if (currNode->client_vm == vm_no) {
            prevNode->next = currNode->next;
            delete currNode;
            currNode = prevNode->next;
            continue;
        }

        /* shift pointers forward once */
        prevNode = currNode;
        currNode = currNode->next;
    }

    return;
}

int SDFSClass::_ack_put(int new_socket, int filename_size, int filedata_size) {

    FileInfoEntry_t* currFileInfoEntry;
    // const int num_replicas = 3;
    // int replica_vms [num_replicas];
    vector<int> replica_vms;

    /* get the filename and the vm who responded with ack_put, then close the socket */
    string sdfsfilename(filename_size, ' ');
    int file_owner;
    int read_bytes;
    printf("ACK_PUT recieved filename size of %d and filedata_size of %d\n", filename_size, filedata_size);
    read_bytes = read(new_socket, &sdfsfilename[0], filename_size);
    read_bytes = read(new_socket, &file_owner, filedata_size);

    /* close connection with the file owner */
    close(new_socket);

    fd_logger->info("PUT: Received 'ack_put' from fileowner {} for sdfsfile {}. Will begin sending new file to replicas", file_owner, sdfsfilename);
    fd_logger->flush();

    /* update the progress of the put job in the file map */
    sem_wait(&_file_map_sem);

    currFileInfoEntry = (*_file_map)[sdfsfilename];
    PutStatus_t* put_status = (PutStatus_t*)(currFileInfoEntry->status1);
    if (put_status == nullptr) {
        perror("PutStatus is nullptr inside of ack_put\n");
        sem_post(&_file_map_sem);
        return -1;
    }
    put_status->job_status[0] = true;
    /* get the VM numbers of the other VMs which holds replicas */
    int currReplicaVM;
    for (int i = 0; i < 3; i++) {
        currReplicaVM = currFileInfoEntry->fileOwnership[i+1];
        /* set job status to true since will not be receiving duplication ack from an unassigned replica */
        if (currReplicaVM == 0) {
            put_status->job_status[i+1] = true;
            continue;
        }
        /* this replica will soon be given a replica of the put */
        else {
            replica_vms.push_back(currReplicaVM);
        }
    }

    sem_post(&_file_map_sem);

    /* tell the file owner who to send replicas to */
    if (replica_vms.size() > 0) {
        if (_request_duplication(sdfsfilename, file_owner, &replica_vms[0], replica_vms.size()) < 0) {
            perror("Error from _ack_put calling _request_duplication\n");
            return -1;
        }
    }

    fd_logger->info("PUT: Leader has sent duplication requests to file owner {} for sdfsfile {}", file_owner, sdfsfilename);
    fd_logger->flush();

    return 0;
}

// leader receive ack from file owner or replica vm deal with that
int SDFSClass::_ack_get(int new_socket, int filename_size, int filedata_size) {

    FileInfoEntry_t* currFileInfoEntry;

    /* get the filename or replica vm and the vm who responded with ack_get, then close the socket */
    string sdfsfilename(filename_size, ' ');
    int get_handler;
    int read_bytes;
    printf("ACK_GET recieved filename size of %d and filedata_size of %d\n", filename_size, filedata_size);
    read_bytes = read(new_socket, &sdfsfilename[0], filename_size);
    read_bytes = read(new_socket, &get_handler, filedata_size);

    /* close connection with the file owner */
    close(new_socket);

    fd_logger->info("GET: Received 'ack_get' from fileowner or replica vm {} for sdfsfile {}. Will begin sending new file to replicas", get_handler, sdfsfilename);
    fd_logger->flush();

    // update the progress of the get job in the file map
    sem_wait(&_file_map_sem);

    currFileInfoEntry = (*_file_map)[sdfsfilename];

    // check which vm_no is for this ack_get
    bool wasvm1 = true;
    if(currFileInfoEntry->vm_no_1==get_handler){
        currFileInfoEntry->c_o1 = 'I';
        currFileInfoEntry->vm_no_1 = 0;
        delete (GetStatus_t*)(currFileInfoEntry->status1);
        wasvm1 = true;
    }else if(currFileInfoEntry->vm_no_2==get_handler){
        currFileInfoEntry->c_o2 = 'I';
        currFileInfoEntry->vm_no_2 = 0;
        delete (GetStatus_t*)(currFileInfoEntry->status2);
        wasvm1 = false;
    }else{
        perror("Get_handler mismatch with current running read job inside of ack_put\n");
        sem_post(&_file_map_sem);
        return -1; 
    }

    fd_logger->info("READ_FINISH at leader {} filename: {}", _machine_no, sdfsfilename);
    fd_logger->flush();
    // assign next job if we can
    _queue_next_job(currFileInfoEntry);

    // assign any new jobs from queue if any
    sem_post(&_file_map_sem);

    return 0;
}

int SDFSClass::_ack_delete(int new_socket, int filename_size, int filedata_size) {

    return 0;
}

/* either for a put or vm failure, request a file owner to send replicas to the specified vms */
int SDFSClass::_request_duplication(string sdfsfilename, int file_owner, int* vm_targets, int vm_targets_size) {

    /* form tcp connection */
    int client_fd;
    if (_form_outgoing_tcp_connection(file_owner, client_fd) < 0) {
        perror("Error forming outgoing tcp connection in _request_duplication");
        return -1;
    }

    /* send message header */
    tcp_message_header_t msg_hdr(duplicate_replicas, strlen(sdfsfilename.c_str()), vm_targets_size * sizeof(int));

    if (send(client_fd, &msg_hdr, sizeof(msg_hdr), 0) < 0) {
        perror("Error sending message header in _request_duplication\n");
        return -1;
    }

    /* send filename first */
    if (send(client_fd, sdfsfilename.c_str(), strlen(sdfsfilename.c_str()), 0) < 0) {
        perror("Error sending filename in _request_duplication\n");
        return -1;
    }

    /* now send other vms */
    if (send(client_fd, vm_targets, vm_targets_size * sizeof(int), 0) < 0) {
        perror("Error sending array of vms that should receive replica in _request_duplication\n");
        return -1;
    }

    /* close tcp connection */
    close(client_fd);


    return 0;
}

/* a vm is letting the leader know that they sufilled_replica_spaceccessfully received a replica as well as which replica they received */
void SDFSClass::_ack_duplication(int new_socket, uint32_t filename_size, uint64_t filedata_size) {

    /* get the filename and the vm who responded with ack_put, then close the socket */
    string sdfsfilename(filename_size, '\n');
    int file_owner;
    int vm_replica;
    int read_bytes;
    printf("ACK_DUPLICATION: Leader recieving %d bytes for filename and %ld bytes for filedata_size\n", filename_size, filedata_size);
    read_bytes = read(new_socket, &sdfsfilename[0], filename_size);
    read_bytes = read(new_socket, &vm_replica, filedata_size);
    printf("ACK_DUPLICATION: Leader is dealing with file %s from vm %d\n", sdfsfilename.c_str(), vm_replica);
    /* close connection with replica */
    close(new_socket);

    fd_logger->info("ACK_REPLICATION: Leader has received 'ack_replica' from vm {} for sdfsfile {}", vm_replica, sdfsfilename);
    fd_logger->flush();

    /* update the progress of the put job in the file map */
    sem_wait(&_file_map_sem);

    FileInfoEntry_t* currFileInfoEntry = (*_file_map)[sdfsfilename];

    /* if the current job is for a put, the acknowledgement was that the vm received the new write */
    if (currFileInfoEntry->c_o1 == 'W') {
        int replica_idx = -1;
        for (int i = 1; i < 4; i++) {
            if (currFileInfoEntry->fileOwnership[i] == vm_replica) {
                replica_idx = i;
                break;
            }
        }
        if (replica_idx == -1) {
            perror("Received ack_replica from a vm who is not recorded as having a replica\n");
            sem_post(&_file_map_sem);
            return;
        }

        /* note that the replica completed updating its file */
        PutStatus_t* job_status = (PutStatus_t*)(currFileInfoEntry->status1);
        job_status->job_status[replica_idx] = true;

        /* check if put has completed. if it has, queue a new job for the file */
        bool job_completed = true;
        for (int i = 0; i < 4; i++) {
            if (job_status->job_status[i] == false) {
                job_completed = false;
                break;
            }
        }

        /* the put has completed */
        if (job_completed) {

            fd_logger->info("DUPLICATION: Final replica was successful, queueing next job if any for sdfsfile {}", sdfsfilename);
            fd_logger->info("END_INSERT: File either finished putting or updating;  Final replica was successful, queueing next job if any for sdfsfile {}", sdfsfilename);
            /* clean up the job status */
            currFileInfoEntry->c_o1 = 'I';
            currFileInfoEntry->vm_no_1 = 0;
            delete (PutStatus_t*)job_status;

            /* assign any new jobs from the queue if any */
            _queue_next_job(currFileInfoEntry);
        }
    }
    /* if the current job is not for a put, then the file was replicated most likely for a vm failure */
    else {
        bool filled_replica_space = false;
        for (int i = 1; i < 4; i++) {
            if ((currFileInfoEntry->fileOwnership[i] == 0) || (currFileInfoEntry->fileOwnership[i] == vm_replica)) {
                filled_replica_space = true;
                currFileInfoEntry->fileOwnership[i] = vm_replica;
                break;
            }
        }
        if (!filled_replica_space) {
            perror("Received ack_replica from a vm who is not recorded as having a replica\n");
            sem_post(&_file_map_sem);
            return;
        }
    }

    /* check if all 4 entries are filled now */
    bool isAllFilled = true;
    for (int i = 0; i < 4; i++) {
        if (currFileInfoEntry->fileOwnership[i] == 0) {
            isAllFilled = false;
            break;
        }
    }

    sem_post(&_file_map_sem);

    if (isAllFilled) {
        fd_logger->info("ACK_FINAL_REPLICATION: Leader has received 'ack_replica' from vm {} for sdfsfile {}", vm_replica, sdfsfilename);
        fd_logger->flush();
    }

    return;
}

void SDFSClass::_append_job_to_queue(QueueObject_t** queue_root, QueueObject_t* job) {
    
    /* the queue is empty, place this job at the front */
    if (*queue_root == nullptr) {
        *queue_root = job;
        return;
    }

    QueueObject_t* currNode = *queue_root;
    while(currNode->next != nullptr) {
        currNode = currNode->next;
    }

    currNode->next = job;

    return;
}

void SDFSClass::_queue_next_job(FileInfoEntry_t* entry) {

    /* check if both queues are not empty */
    if (entry->wq != nullptr && entry->rq != nullptr) {

        /* choose to pop a read if that is preferred */
        if (entry->preferred_queue == 'R') {
            if (entry->c_o1 == 'I') {

                /* update file map */
                entry->c_o1 = 'R';
                entry->vm_no_1 = entry->fileOwnership[0];
                entry->status1 = new GetStatus();

                /* notify the vm */
                /* for reads, c_o1 will always correspond to the file owner */
                _send_assigned_job(redirect_get, entry->fileOwnership[0], entry->rq->client_vm, entry->fileName, entry->rq->isMultiRead);
 
                QueueObject_t* nextjob = entry->rq->next;
                QueueObject_t* assignedJob = entry->rq;
                entry->rq = nextjob;
                delete assignedJob;
            }
            else if (entry->c_o2 == 'I') {

                /* update file map */
                entry->c_o2 = 'R';
                entry->vm_no_2 = entry->fileOwnership[1];
                entry->status2 = new GetStatus();

                /* notify the vm */
                /* for reads, c_o2 will always correspond to the first replica */
                _send_assigned_job(redirect_get, entry->fileOwnership[1], entry->rq->client_vm, entry->fileName, entry->rq->isMultiRead);

                QueueObject_t* nextjob = entry->rq->next;
                QueueObject_t* assignedJob = entry->rq;
                entry->rq = nextjob;
                delete assignedJob;
            }
            /* error, could not queue a read */
            else {

                return;
            }

            /* modify the preferences if we have had more than 4 consecutive blocking reads */
            entry->rc++;
            if (entry->rc > 4) {
                entry->rc = 0;
                entry->preferred_queue = 'W';
            }
        }
        /* choose to pop a write if that is preferred */
        else {
            if (entry->c_o1 == 'I' && entry->c_o2 == 'I') {

                entry->c_o1 == 'W';
                entry->vm_no_1 = 0;
                entry->status1 = new PutStatus();

                /* notify the vm */
                /* writes always first go to the file owner */
                _send_assigned_job(redirect_put, entry->fileOwnership[0], entry->wq->client_vm, entry->fileName);

                /* pop the job off the queue */
                QueueObject_t* nextJob = entry->wq->next;
                QueueObject_t* assignedJob = entry->wq;
                entry->wq = nextJob;
                delete assignedJob;

            }
            /* error, could not queue a write */
            else {

                return;
            }

            /* modify the preferences if we have had more than 4 consecutive blocking writes */
            entry->wc++;
            if (entry->wc > 4) {
                entry->wc = 0;
                entry->preferred_queue = 'R';
            }
        }

    }
    /* pop a write if possible */
    else if (entry->wq != nullptr) {
        if (entry->c_o1 == 'I' && entry->c_o2 == 'I') {

            entry->c_o1 == 'W';
            entry->vm_no_1 = 0;
            entry->status1 = new PutStatus();

            /* notify the vm */
            /* writes always first go to the file owner */
            _send_assigned_job(redirect_put, entry->fileOwnership[0], entry->wq->client_vm, entry->fileName);

            /* pop the job off the queue */
            QueueObject_t* nextJob = entry->wq->next;
            QueueObject_t* assignedJob = entry->wq;
            entry->wq = nextJob;
            delete assignedJob;

            entry->rc = 0;
        }
        /* could not queue a write due to current read operations */
        else {
            return;
        }
    }
    /* pop a read if possible (which it should be always)*/
    else if (entry->rq != nullptr) {
        if (entry->c_o1 == 'I') {

            /* update file map */
            entry->c_o1 = 'R';
            entry->vm_no_1 = entry->fileOwnership[0];
            entry->status1 = new GetStatus();

            /* notify the vm */
            _send_assigned_job(redirect_get, entry->fileOwnership[0], entry->rq->client_vm, entry->fileName, entry->rq->isMultiRead);

            QueueObject_t* nextjob = entry->rq->next;
            QueueObject_t* assignedJob = entry->rq;
            entry->rq = nextjob;
            delete assignedJob;

            entry->wc = 0;
        }
        else if (entry->c_o2 == 'I') {

            /* update file map */
            entry->c_o2 = 'R';
            entry->vm_no_2 = entry->fileOwnership[1];
            entry->status2 = new GetStatus();

            /* notify the vm */
            _send_assigned_job(redirect_get, entry->fileOwnership[1], entry->rq->client_vm, entry->fileName, entry->rq->isMultiRead);

            QueueObject_t* nextjob = entry->rq->next;
            QueueObject_t* assignedJob = entry->rq;
            entry->rq = nextjob;
            delete assignedJob; 

            entry->wc = 0;
        }
        /* error, could not queue a read */
        else {

            return;
        }
    }

}

/* send appropiate messages to target vm for assigned jobs depending on msg type */
void SDFSClass::_send_assigned_job(message_header msg_hdr, int target_vm, int client_vm, string sdfsfilename, bool isMultiread /* = false*/) {

    switch (msg_hdr)
    {
    case redirect_put:
    {
        fd_logger->info("FUNCTION: <_send_assigned_job> Sending job via tcp with header 'redirect_put' to target vm {} from client vm {} with sdfsfilename {}", target_vm, client_vm, sdfsfilename);
        fd_logger->flush();

        /* form tcp connection with the file's owner */
        int client_fd;
        if (_form_outgoing_tcp_connection(target_vm, client_fd) < 0) {
            perror("Error forming outgoing tcp connection in _ask_vm_store");
            return;
        }

        /* send message header */
        tcp_message_header_t tcp_msg_hdr = tcp_message_header(redirect_put, sdfsfilename.length(), sizeof(client_vm), false);

        if (send(client_fd, &tcp_msg_hdr, sizeof(tcp_msg_hdr), 0) < 0) {
            perror("Error sending message header in _redirect_put");
            return;
        }

        /* send data which is the filename and the VM they should connect to */
        if (send(client_fd, &sdfsfilename[0], strlen(sdfsfilename.c_str()), 0) < 0) {
            perror("Error sending filename data in _redirect_put");
        }

        if (send(client_fd, &client_vm, sizeof(client_vm), 0) < 0 ) {
            perror("Error sending client_vm number in _redirect_put");
            return;
        }

        /* close tcp connection */
        close(client_fd);

        fd_logger->info("FUNCTION: <_send_assigned_job> finished function");
        fd_logger->flush();
        
        break;
    }
    case redirect_get:
    {
        fd_logger->info("FUNCTION: <_send_assigned_job> Sending job via tcp with header 'redirect_get' to target vm {} from client vm {} with sdfsfilename {}", target_vm, client_vm, sdfsfilename);
        fd_logger->flush();

        // form tcp connection with the file's owner
        int client_fd;
        if (_form_outgoing_tcp_connection(target_vm, client_fd) < 0) {
            perror("Error forming outgoing tcp connection in _ask_vm_store");
            return;
        }

        /* send message header */
        tcp_message_header_t tcp_msg_hdr = tcp_message_header(redirect_get, sdfsfilename.length(), sizeof(client_vm), isMultiread);

        if (send(client_fd, &tcp_msg_hdr, sizeof(tcp_msg_hdr), 0) < 0) {
            perror("Error sending message header in _redirect_get");
            return;
        }

        /* send data which is the filename and the VM they should connect to */
        if (send(client_fd, &sdfsfilename[0], strlen(sdfsfilename.c_str()), 0) < 0) {
            perror("Error sending filename data in _redirect_get");
        }

        if (send(client_fd, &client_vm, sizeof(client_vm), 0) < 0 ) {
            perror("Error sending client_vm number in _redirect_get");
            return;
        }

        /* close tcp connection */
        close(client_fd);

        fd_logger->info("FUNCTION: <_send_assigned_job> finished function");
        fd_logger->flush(); 

        break;
    }
    case redirect_delete:
    {
        fd_logger->info("FUNCTION: <_send_assigned_job> Sending job via tcp with header 'redirect_delete' to target vm {} from client vm {} with sdfsfilename {}", target_vm, client_vm, sdfsfilename);
        fd_logger->flush();

        break;
    }
    default:
        perror("Cannot assign job for the given msg_hdr");
        break;
    }

}

// leader handle multiread request from user vm
void SDFSClass::_handle_multiread(int new_socket, uint32_t filename_size, uint64_t filedata_size){

    /* read the filename */
    string sdfsfilename(filename_size, ' '); // init empty string
    int bytesRead;
    bytesRead = read(new_socket, &sdfsfilename[0], filename_size);

    string str_vms(filedata_size, ' ');
    bytesRead = read(new_socket, &str_vms[0], filedata_size);

    bool ifFulfill = false;
    FileInfoEntry_t* currFileInfoEntry;

    sem_wait(&_file_map_sem);
    // check whether the file user request exist (multiread)
    if(_file_map->count(sdfsfilename)){

        currFileInfoEntry = (*_file_map)[sdfsfilename]; 
        // check the write job queue for delete request
        QueueObject_t* currWQ = currFileInfoEntry->wq;
        ifFulfill = true;
        while(currWQ!=nullptr){
            // if there is any one Delete in write queue at this time, we say leader cannot handle the get request
            if(currWQ->operation=='D'){
                ifFulfill = false;
                break;
            }
        }
        // then check the delete status for op1
        if(currFileInfoEntry->c_o1=='W'&&((PutStatus_t*)(currFileInfoEntry->status1))->isDelete)
            ifFulfill = false;
    }

    if(send(new_socket,&ifFulfill,sizeof(ifFulfill),0)<0){
        perror("leader in handle_multiread send fulfill request tcp message error\n");
    }

    /* close the connection after telling whether can fulfill the get request */
    close(new_socket);

    // file don't exist in leader's map or there is any delete in write queue, directly return
    if(!ifFulfill){
        fd_logger->info("MULTIREAD: Leader cannot fulfill the request for sdfs file {}", sdfsfilename);
        fd_logger->flush();
        sem_post(&_file_map_sem);
        return ;
    }

    fd_logger->info("MULTIREAD: Leader is starting multiread with request for sdfs file {} | excess: filename_size {}, filedata_size:str_vms {}", sdfsfilename, filename_size, filedata_size);
    fd_logger->flush();

    // begin dealing with vms
    stringstream ss(str_vms);
    string temp_vm;
    while(getline(ss, temp_vm, ' ')){
        //read one vm
        int cur_multi_vm = stoi(temp_vm);    // the sdfsfile is being writing or (two vms and reading now), add get request to the job queue
        if(currFileInfoEntry->c_o1 == 'W' || (currFileInfoEntry->c_o1 == 'R' && currFileInfoEntry->c_o2 == 'R')){
            fd_logger->info("MULTIREAD: sdfs filename {} cannot be assigned at the moment, will be queued instead", sdfsfilename);
            fd_logger->flush(); 

            QueueObject_t* newReadJob = new QueueObject(cur_multi_vm, 'R', true);
            _append_job_to_queue(&currFileInfoEntry->rq, newReadJob);
        }
        // can assign the job right now
        else {
            // check which vm can fulfill this read request
            int assign_get_vm;
            if(currFileInfoEntry->c_o1 == 'I'){
                // assign the job to fileowner
                assign_get_vm = currFileInfoEntry->fileOwnership[0];
                currFileInfoEntry->c_o1 = 'R';
                currFileInfoEntry->vm_no_1 = assign_get_vm;
                currFileInfoEntry->status1 = new GetStatus();
            }else{
                // assign the job to o2 and second free vm(replica)
                if (currFileInfoEntry->fileOwnership[1] == 0) {
                    perror("FATAL ERROR: ASSIGNING READ TO A VM 0\n");
                }
                assign_get_vm = currFileInfoEntry->fileOwnership[1];
                currFileInfoEntry->c_o2 = 'R';
                currFileInfoEntry->vm_no_2 = assign_get_vm;
                currFileInfoEntry->status2 = new GetStatus();
            }

            // form a tcp connection to send the assigned job to the vm
            _send_assigned_job(redirect_get, assign_get_vm, cur_multi_vm, sdfsfilename, true);

            fd_logger->info("MULTIREAD: sdfs filename {} can be assigned, giving job to client {} with message 'redirect_get'", sdfsfilename, cur_multi_vm);
            fd_logger->flush();
        }
    }

    sem_post(&_file_map_sem);

}
