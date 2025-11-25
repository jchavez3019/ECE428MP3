#include "sdfs_class.hpp"

/*
Description:
    Initialize SDFSClass object with configuration json object 
Inputs:
    VMConfigSettings_t vm_obj -- ip/hostname/port information for all VM's
Outputs:
    None
Returns:
    None
*/
SDFSClass::SDFSClass(VMConfigSettings_t vm_obj) {

    /* save vm_obj for future refernce */
    _vm_obj = vm_obj;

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
int SDFSClass::_init() {

    /* initialize functional pointers and sizes */
    _functional_vm_response = nullptr;
    _functional_vm_snapshot = nullptr;
    _functional_size = 0;

    /* create a thread pool to call functions */

    /* first creating a sigmask to give to the thread pool so that threads don't get interrupted on SIGALRM */
    sigset_t threadpool_mask;
    /* intialize new mask */
    sigemptyset(&threadpool_mask);
    sigaddset(&threadpool_mask, SIGALRM);
    _thread_pool = new ThreadPool(12, threadpool_mask);
    _thread_pool->Start();
    printf("Num of hardware threads: %d, num threads in pool %d\n", _thread_pool->max_hardware_threads(), _thread_pool->num_threads());

    /* set unorder_map to nullptr */
    _file_map = nullptr;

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
    _udp_port_no = _vm_obj.all_port_no[idx];
    _tcp_port_no = _udp_port_no + 1; // tcp port no is just udp port no + 1

    /* set the time interval*/
    _Tgossip = _vm_obj.t_gossip;
    _Tfail = _vm_obj.t_failure;
    _Tcleanup = _vm_obj.t_cleanup;

    /* initialize stop flags */
    _thread_out_stop_flag = 0;
    _thread_in_stop_flag = 0;

    /* initialize membership list size */
    _membership_list = nullptr;
    _membership_list_size = 0;


    /* intiailize semaphores */
    sem_init(&_ML_sem, 1, 1);
    sem_init(&_bw_sem, 1, 1);
    sem_init(&_file_map_sem, 1, 1);

    /* change log format*/
    string log_path = "../../log_files/machine."+to_string(_machine_no)+".log";
    /* truncate the log file every time*/
    fd_logger = spdlog::basic_logger_mt("machine_log", log_path, true);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%f] %v");

    /* create any directories if they are missing */
    for (int i = 0; i < _vm_obj.directories.size(); i++)  {
        const filesystem::path currPath = _vm_obj.directories[i];
        if (create_directories(currPath)) {
            fd_logger->info("INITIALIZATION: File path {} was created", _vm_obj.directories[i]);
        }
        else {
            fd_logger->info("INITIALIZATION: File path {} already existed", _vm_obj.directories[i]);
        }
    }

    printf("Start of socket initialization\n");
    fd_logger->info("INITIALIZATION: Setting up sockets");

    /* initialize socket file descriptor for sending udp messages */
    int opt = 1;
    if ( (_out_udp_sock_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }
    if (setsockopt(_out_udp_sock_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
    perror("setsockopt on out");
    exit(EXIT_FAILURE);
    }

    fd_logger->info("INITIALIZATION: set outgoing udp socket file descriptor");

    /* initialize socket file descriptor for receiving udp messages */
    if ( (_in_udp_sock_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }
    if (setsockopt(_in_udp_sock_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
        perror("setsockopt on in");
        exit(EXIT_FAILURE);
    }

    fd_logger->info("INITIALIZATION: set incoming udp socket file descriptor");

    /* initialize tcp socket file descriptor for receiving tcp messages */
    if ( (_in_tcp_sock_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0 ) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }
    if (setsockopt(_in_tcp_sock_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
        perror("setsockopt on in");
        exit(EXIT_FAILURE);
    }

    fd_logger->info("INITIALIZATION: set incoming tcp socket file descriptor");

    /* filling out server information and initializing incoming udp socket file descriptor */
    memset(&_my_udp_servaddr, 0, sizeof(_my_udp_servaddr));
    _my_udp_servaddr.sin_family    = AF_INET; // IPv4
    _my_udp_servaddr.sin_port = htons(_udp_port_no);
    // Convert IPv4 and IPv6 addresses from text to binary
    // form
    if (inet_pton(AF_INET, curr_ip, &_my_udp_servaddr.sin_addr) <= 0) {
        printf("\nInvalid address/ Address not supported \n");
        exit(1);
        // return -1;
    }
    if ( bind(_in_udp_sock_fd, (const struct sockaddr *)&_my_udp_servaddr, sizeof(_my_udp_servaddr)) < 0 ) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    fd_logger->info("INITIALIZATION: binded incoming udp socket file descriptor");

    /* filling out server information and initializing incoming tcp socket file descriptor */
    // Convert IPv4 and IPv6 addresses from text to binary
    // form
    memset(&_my_tcp_servaddr, 0, sizeof(_my_tcp_servaddr));
    _my_tcp_servaddr.sin_family    = AF_INET; // IPv4
    _my_tcp_servaddr.sin_port = htons(_tcp_port_no);
    if (inet_pton(AF_INET, curr_ip, &_my_tcp_servaddr.sin_addr) <= 0) {
        printf(
            "\nInvalid address/ Address not supported \n");
        return 0;
    }
  
    // Forcefully attaching socket to the port 8080
    if (bind(_in_tcp_sock_fd, (struct sockaddr*)&_my_tcp_servaddr, sizeof(_my_tcp_servaddr)) < 0) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    fd_logger->info("INITIALIZATION: binded incoming tcp socket file description");

    // max connnection is 9?
    if (listen(_in_tcp_sock_fd, MAX_CONNECTIONS) < 0) {
        perror("listen failed");
        exit(EXIT_FAILURE);
    }

    fd_logger->info("INITIALIZATION: begun listening on incoming tcp socket file descriptor");

    /* initialize signal table; we're blocking SIGALRM from main thread and any new threads */
    struct sigaction sact;
    sigset_t new_mask;
    /* intialize new mask */
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGALRM);
    /* block SIGALRM */
    pthread_sigmask(SIG_BLOCK, &new_mask, nullptr);

    fd_logger->info("INIT from [{}]", _machine_no);

    int pid = getpid(); // get it as per your OS
    timeval t;
    gettimeofday(&t, NULL);
    srand(t.tv_usec * t.tv_sec * pid);

    /* begin membership Gossiping */
    printf("Beginning fault detection\n");
    fd_logger->flush();
    begin();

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
SDFSClass::~SDFSClass() {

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
    close(_in_udp_sock_fd);
    close(_out_udp_sock_fd);
    close(_in_tcp_sock_fd);
    // close(_out_tcp_sock_fd);
    
    fd_logger->info("LOCAL_LEAVE [machine {}]", _machine_no);
    // fd_logger->flush();

    /* if we were the leader, then _file_map will not be null and we need to delete it */
    delete _file_map;

    /* end all the tasks on the thread pool and delete the thread pool */
    _thread_pool->Stop();
    while (_thread_pool->busy()) {}
    delete _thread_pool;
    

    return;
}

int SDFSClass::_form_outgoing_tcp_connection(int vm_target, int & client_fd) {
    int status, valread;
    struct sockaddr_in serv_addr;

    // set up socket
    if ((client_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("\n Socket creation error \n");
        return -1;
    }

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(_vm_obj.all_port_no[vm_target-1] + 1);

    /* get the ip address of the other VM by host name (IP's are not static amongst VMs)*/
    string curr_host_name = _vm_obj.all_host_names[vm_target-1];
    struct hostent *host_entry;
    host_entry = gethostbyname(curr_host_name.c_str());
    const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));

    // Convert IPv4 and IPv6 addresses from text to binary
    // form
    if (inet_pton(AF_INET, curr_ip, &serv_addr.sin_addr)
        <= 0) {
        perror("\nInvalid address/ Address not supported \n");
        return -1;
    }

    // begin connect
    if ((status
            = connect(client_fd, (struct sockaddr*)&serv_addr,
                    sizeof(serv_addr)))
        < 0) {
        perror("\nConnection Failed \n");
        return -1;
    }

    return 0;
}


/* forever running thread to handle incoming tcp connections */
void* SDFSClass::receive_tcp_connnection(void* context) {
    int ignore_bytes;
    /* convert arg to object instance */
    SDFSClass* obj_inst = (SDFSClass*)context;    

    int new_socket;
    struct sockaddr_in address;
    int addrlen = sizeof(address);

    // forever loop
    while(1){
        /* Blocking function that waits for a new request */
        if ((new_socket = accept(obj_inst->_in_tcp_sock_fd, (struct sockaddr*)&address, (socklen_t*)&addrlen)) < 0) {
            perror("accept failure");
            exit(EXIT_FAILURE);
        }

        /* read the tcp header */
        tcp_message_header tcp_msg_hdr;
        ignore_bytes = read(new_socket, &tcp_msg_hdr, sizeof(tcp_msg_hdr));

        message_header msg_hdr = tcp_msg_hdr.header;
        uint32_t filename_size = tcp_msg_hdr.filename_size;
        uint64_t filedata_size = tcp_msg_hdr.filedata_size;
        
        switch (msg_hdr)
        {
        case request_put:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_put', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_redirect_put), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case redirect_put:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'redirect_put', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_host_handle_put), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case askfor_put:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'askfor_put', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_client_handle_put), obj_inst, new_socket);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case ack_put:{
            /* queue the job */
            obj_inst->fd_logger->info("TCP INCOMING: Received 'ack_put', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_ack_put), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case request_get:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_get', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_redirect_get), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case redirect_get:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'redirect_get', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_host_handle_get), obj_inst, new_socket, filename_size, filedata_size, tcp_msg_hdr.isMultiread);
            obj_inst->_thread_pool->QueueJob(fn);  
            break;
        }
        case askfor_get:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'askfor_get', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_client_handle_get), obj_inst, new_socket, filename_size, filedata_size, tcp_msg_hdr.isMultiread);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case ack_get:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'ack_get', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_ack_get), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case request_delete:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_delete', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_redirect_delete), obj_inst, new_socket, filename_size);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case redirect_delete:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'redirect_delete', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_handle_delete), obj_inst, new_socket, filename_size);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case ack_delete:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'ack_delete', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_ack_delete), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case give_replica_file:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'give_replica_file', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_receive_replica), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn); 
            break;
        }
        case duplicate_replicas:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'duplicate_replicas', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_give_replica), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);  
            break;
        }
        case ack_replica:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'ack_replica', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_ack_duplication), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case request_list:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_list', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_handle_ls), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case send_list:{
            // no need, in the same tcp connection with request list
            break;
        }
        case request_store:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_store', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_handle_store), obj_inst, new_socket);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case request_grep:{
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_grep', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_handle_grep), obj_inst, new_socket);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case new_leader_send_store:{
            // auto fn = bind(mem_fn(&SDFSClass::_handle_grep), obj_inst, new_socket);
            // obj_inst->_thread_pool->QueueJob(fn);
            close(new_socket);
            break;
        }
        case introduce_request:
        {
            obj_inst->fd_logger->info("TCP INCOMING: Received 'introduce_request', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_ack_introduce_req), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        case request_multiread:
        {
            obj_inst->fd_logger->info("TCP INCOMING: Received 'request_multiread', placing job into threadpool");
            auto fn = bind(mem_fn(&SDFSClass::_handle_multiread), obj_inst, new_socket, filename_size, filedata_size);
            obj_inst->_thread_pool->QueueJob(fn);
            break;
        }
        default:{
            perror("Error from tcp receive thread, got unidentified msg hdr\n");
            break;
        }
        } 

        obj_inst->fd_logger->flush();

        

    }
    return 0;
}

unsigned int SDFSClass::_hash(const std::string& key, int num_vms) {
    // Bernstein Hash
    unsigned int h = 0;
    for (size_t i = 0; i < strlen(key.c_str()); i++)
        h = 33 * h + key[i];

    // printf("_hash did %d iterations on name %s, last key is %d\n", strlen(key.c_str()), key.c_str(), key[strlen(key.c_str()) - 1]);
    return (h % num_vms) + 1;
}