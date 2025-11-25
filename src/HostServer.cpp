#include "HostServer.hpp"
#include <csignal>
#include <endian.h>


/* Global socket value used only by child processes so that it can be accessed by its signal handler */
static int child_socket = 0;

/* There can only be one of a host server running, and this will point to that instance */
HostServer* HostServer::_uniqueInstance = nullptr;

/* 
Description:
    Default constructor for HostServer. 
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Sets _uniqueInstance pointer. 
*/
HostServer::HostServer() {
    _machine_no = 0;
    _ip_addr = DEFAULT_IP_ADDR;
    _port_no = DEFAULT_PORT;
    _serverInitialized = false;
    _childProcesses = nullptr;
    this->HostServer::_uniqueInstance = this;
    _responseCallback = &_defaultCallback;
}

/* 
Description:
    Constructor for HostServer that accepts an IP Address.  
Inputs:
    string ip_addr -- Sets the IP address of the server
Outputs:
    None
Returns:
    None
Effects:
    Sets _uniqueInstance pointer. 
*/
HostServer::HostServer(string ip_addr) {
    _machine_no = 0;
    _ip_addr = ip_addr;
    _port_no = DEFAULT_PORT;
    _serverInitialized = false;
    _childProcesses = nullptr;
    this->HostServer::_uniqueInstance = this;
    _responseCallback = &_defaultCallback;
}

/* 
Description:
    Constructor for HostServer that accepts a port number. 
Inputs:
    int port_no -- Sets the port number for the server
Outputs:
    None
Returns:
    None
Effects:
    Sets _uniqueInstance pointer. 
*/
HostServer::HostServer(int port_no) {
    _machine_no = 0;
    _ip_addr = DEFAULT_IP_ADDR;
    _port_no = port_no;
    _serverInitialized = false;
    _childProcesses = nullptr;
    this->HostServer::_uniqueInstance = this;
    _responseCallback = &_defaultCallback;
}

/* 
Description:
    Constructor for HostServer that accepts a VMConfigSettings_t object. 
Inputs:
    VMConfigSettings_t vm_obj -- Sets the port number and ip address from Json configuration file
Outputs:
    None
Returns:
    None
Effects:
    Sets _uniqueInstance pointer. 
*/
HostServer::HostServer(VMConfigSettings_t vm_obj) {
    
    int idx = vm_obj.my_machine_no - 1;
    _machine_no = vm_obj.my_machine_no;

    /* get ip address from host name of the machine */
    string curr_host_name = vm_obj.all_host_names[idx];
    struct hostent *host_entry;
    host_entry = gethostbyname(curr_host_name.c_str());
    const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));

    _ip_addr = string(curr_ip);
    _port_no = vm_obj.all_port_no[idx];
    _serverInitialized = false;
    _childProcesses = nullptr;
    this->HostServer::_uniqueInstance = this;
    _responseCallback = &_defaultCallback;
}

/* 
Description:
    Constructor for HostServer that accepts an ip address and a port number.  
Inputs:
    string ip_addr -- Sets the IP address for the server
    int port_no -- Sets the port number for the server
Outputs:
    None
Returns:
    None
Effects:
    Sets _uniqueInstance pointer. 
*/
HostServer::HostServer(string ip_addr, int port_no) {
    _ip_addr = ip_addr;
    _port_no = port_no;
    _serverInitialized = false;
    _childProcesses = nullptr;
    this->HostServer::_uniqueInstance = this;
    _responseCallback = &_defaultCallback;
}

/* 
Description:
    Checks if the server can run, and does so if possible. 
Inputs:
    None
Outputs:
    None
Returns:
    -1 -- Server was already initialized, cannot reinitialize
    0 -- Server successfully initialized
Effects:
    Opens socket connection
*/
int HostServer::initServer() {
    if (_serverInitialized)
        return -1;
    
    _serverInitialized = true;
    _initServer(_ip_addr, _port_no);

    return 0;
}

/* 
Description:
    Displays the port number and IP address that the server is configured for. 
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Prints to the terminal
*/
void HostServer::displayInfo() {
    printf("Using port %d on IP: %s\n", _port_no, _ip_addr.c_str());
}

/*
Description:
    User specified function for what child processes should do in response to a newly accepted 
    socket connection
Inputs:
    SigCallback_t newResponseCallback -- function to be used by child processes
Outputs:
    None
Returns:
    0 -- successful
Effects:
    Updates _responseCallback function pointer
*/
int HostServer::setNewResponseCallback(SigCallback_t newResponseCallback) {
    _responseCallback = newResponseCallback;
    return 0;
}

/*
Description:
    Private function responsible for initializing the server.  
Inputs:
    string ip_addr -- ip address to use
    int port_no -- port number to use
Outputs:
    None
Returns:
    0 -- When server terminates
    -1 -- there was an error with running the server
Effects:
    Use infinite while loop which means once this is called, nothing can be run after
    initializing the server. For that reason, this server should be forked off
    as a separate process.
    This function upon accepting a request will fork children to handle those requests. 
    Every forked child is appended to the _childProcesses linked list.
*/
int HostServer::_initServer(string ip_addr, int port_no) {

    /* variable initializations */
    int server_fd, new_socket;
    struct sockaddr_in address;
    int opt = 1;
    int addrlen = sizeof(address);

    // Creating socket file descriptor
    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket failed");
        exit(EXIT_FAILURE);
    }
  
    // Forcefully attaching socket to the port 8080
    if (setsockopt(server_fd, SOL_SOCKET,
                   SO_REUSEADDR | SO_REUSEPORT, &opt,
                   sizeof(opt))) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }
    address.sin_family = AF_INET;
    // Convert IPv4 and IPv6 addresses from text to binary
    // form
    if (inet_pton(AF_INET, _ip_addr.c_str(), &address.sin_addr)
        <= 0) {
        printf(
            "\nInvalid address/ Address not supported \n");
        return -1;
    }
    address.sin_port = htons(_port_no);
  
    // Forcefully attaching socket to the port 8080
    if (bind(server_fd, (struct sockaddr*)&address,
             sizeof(address))
        < 0) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }
    if (listen(server_fd, MAX_CONNECTIONS) < 0) {
        perror("listen failed");
        exit(EXIT_FAILURE);
    }

    /* Setting up signal handler to reap child processes */
    signal(SIGCHLD, _catchReturn);

    int childPID; // PID of newly generated child
    while (1) {

        /* Blocking function that waits for a new request */
        if ((new_socket = accept(server_fd, (struct sockaddr*)&address, (socklen_t*)&addrlen)) < 0) {
            perror("accept failure");
            exit(EXIT_FAILURE);
        }
        
        /* Handles forking decision logic */
        switch(childPID = fork()) {
            case -1: {
                /* error with the fork */
                perror("server fork error");
                close(new_socket);
                shutdown(server_fd, SHUT_RDWR);
                return -1;
            }
            case 0: {
                /* we are the child, handle the request */

                /* store the socket globally so that it can be accessed from the signal handler */
                child_socket = new_socket;
                /* inherits signals but should block sigchild */
                _blockSigChld();
                /* add signal handler for SIGALRM which is received from parent process */
                signal(SIGALRM, _childReturn);
                // printf("Started new child process %d\n", getpid());
                /* handle the request with user defined logic */
                int status = _handleRequest(new_socket);

                /* close the socket and exit with status code */
                close(new_socket);
                // printf("Child %d about to exit with status %d\n", getpid(), status);
                exit(status);
                break;
            }
            default: {
                /* we are the parent, move on */
                // printf("Start of parent fork\n");

                /* block SIGCHLD for atomicity with respect to the _childProcesses linked list */
                _blockSigChld();

                /* append the new child's PID to the list */
                // printf("Child %d was added to list\n", childPID);
                _addChildProcess(childPID);

                /* unblock SIGCHLD */
                _unblockSigChld();

                /* close the new socket; the child owns it now */
                close(new_socket);
                // printf("Before parent continues\n");
                continue;
            }
        }
        
    }

    // closing the listening socket
    shutdown(server_fd, SHUT_RDWR);
    
    return 0;
}

/* 
Description:
    This default callback will be modified to send a log file to a client requesting it.  
Inputs:
    None
Outpus:
    None
Returns:
    0 -- successful
Effects:
    Communicates over socket
*/
int HostServer::_defaultCallback(int newSocket) {


    int ret = sendGrepToClient(newSocket, _uniqueInstance->_machine_no);


    // int valread;
    // char buffer[1024] = {0};
    // char* hello = "Hello from server";
    // valread = read(newSocket, buffer, 1024);
    // printf("%s\n", buffer);
    // send(newSocket, hello, strlen(hello), 0);
    // printf("Hello message sent\n");

    return ret;
}

/*
Description:
    Calls _responseCallback function with the new socket connection.
Inputs:
    int newSocket -- socket file descriptor
Outputs:
    None
Returns:
    Return value of _responseCallback function
Effects:
    None
*/
int HostServer::_handleRequest(int newSocket) {
    return (*_responseCallback)(newSocket);
}

/* 
Description:
    Signal handler for the parent process attached to SIGCHLD. This is responsible for reaping
    dead child processes and removing them from the _childProcesses linked list.
Inputs:
    int sig_num -- the signal number 
Outputs:
    None
Returns:
    None
Effects:
    Removes a child from the _childProcesses linked list
*/
void HostServer::_catchReturn(int sig_num) {

    /* for all the child processes that have ended, catch their return without blocking */
    int wstatus;
    int childPID = 0; 
    while((childPID = wait3(&wstatus, WNOHANG, NULL)) > 0) {
        int remStatus = _uniqueInstance->_removeChildProcess(childPID);
        if (evaluateStatus(wstatus) < 0) {
            printf("pid: %d failed with status %d -> %s\n", childPID, wstatus, sys_siglist[wstatus]);
        }
        else {
            // printf("pid: %d returned with status %d\n", childPID, wstatus);
        }
        
        if (remStatus == 0) {
            // printf("Child process %d has hung up and removed from list\n", childPID);
        }
        else {
            printf("Child process %d has hung up and but could not be found in list for removal\n", childPID);
        }
    };

    return;
}

/* 
Description:
    Signal handler for child processes attached to SIGALRM. SIGALRM is received by all child processes
    in the event that the server is commanded to shut down. Thus SIGALRM acts as a clean up signal
    informing all child processes that they should stop what they are doing, close their connection,
    and exit. 
Inputs:
    int sig_num -- signal number
Outputs:
    None
Returns:
    1 -- child process has successfully ended with status 1 indicating it ended by SIGALRM
Effects:
    Prematurely ends child process
*/
void HostServer::_childReturn(int sig_num) {
    close(child_socket);
    exit(1);
}

/*
Description:
    Adds child process PID to _childProcesses linked list
Inputs:
    int childPID -- the PID of the child process to add to the list
Outputs:
    None
Returns:
    1 -- child successfully appended
Effects:
    Appends to _childProcesses linked list
*/
int HostServer::_addChildProcess(int childPID) {

    int addStatus = -1; // status of the function

    if (_childProcesses == nullptr) {
        /* List is empty, create the first node and save its pointer */
        _childProcesses = new ChildNode(childPID); 
        addStatus = 0;
    }
    else {
        /* Appends new child to end of list */
        ChildNode* currNode = _childProcesses;
        ChildNode* newChildNode = new ChildNode(childPID);
        /* iterate to end of list */
        while (currNode->next != nullptr) {
            currNode = currNode->next;
        }
        currNode->next = newChildNode;
        addStatus = 0;
    }  

    return addStatus;
    
}

/*
Description:
    Removes specified child from _childProcesses linked list.
Inputs:
    int childPID -- PID of child to remove
Outputs:
    None
Returns:
    0 -- child successfully removed
    -1 -- child could not be removed
Effects:
    Removes node from _childProcesses linked list
*/
int HostServer::_removeChildProcess(int childPID) {

    int removeStatus = -1; // status of the function

    if (_childProcesses == nullptr) {
        /* list is empty, cannot remove child */
        removeStatus = -1;
    }
    else if (_childProcesses->pid_val == childPID) {
        /* child is the parent of the list*/
        ChildNode* newParent = _childProcesses->next;
        delete _childProcesses;
        _childProcesses = newParent;
        removeStatus = 0;
    }
    else {
        /* child is not the parent of the list, must be found and removed */
        ChildNode* currNode = _childProcesses->next;
        ChildNode* prevNode = _childProcesses;
        while (currNode != nullptr) {
            if (currNode->pid_val == childPID) {
                prevNode->next = currNode->next;
                delete currNode;
                removeStatus = 0;
                break;
            }
            prevNode = currNode;
            currNode = currNode->next;
        }
    }

    return removeStatus;
}

/*
Description:
    Deletes all nodes in the _childProcesses list.
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Deletes entire _childProcesses list
*/
void HostServer::_removeAllChildProcesses() {
    /* delete the list of child processes */
    ChildNode* currNode = _childProcesses;
    ChildNode* nextNode;
    while (currNode != nullptr) {
        nextNode = currNode->next;
        delete currNode;
        currNode = nextNode;
    }
    _childProcesses = nullptr;

}

/*
Description:
    Server clean up upon destruction or parent procecess interuption. 
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Deletes _childProcesses linked list.
    Ends all child processes.
    Exits server parent process. 
*/
void HostServer::_cleanup() {

    /* block SIGCHLD while manipulating list */
    _blockSigChld();

    /* send SIGALARM to all child processes */
    ChildNode* currNode = _childProcesses;
    int sig_status;
    while (currNode != nullptr) {
        sig_status = kill(currNode->pid_val, SIGALRM);
        if (sig_status == EPERM) {
            printf("Failed to send SIGALRM to PID: %d due to permissions\n", currNode->pid_val);
        }
        else if (sig_status == ESRCH) {
            printf("Failed to send SIGALRM to PID: %d due to the PID being nonexistent\n", currNode->pid_val);
        }
        else {
            printf("Successfully send SIGALRM to PID: %d\n", currNode->pid_val);
        }
        // if need to add this ?
        // currNode = currNode->next; 
    }

    /* remove all child processes from the list */
    _removeAllChildProcesses();

    /* unblock SIGCHLD */
    _unblockSigChld();

    /* block until all child processes have hung up */
    int wpid, wstatus;
    while ((wpid = wait(&wstatus)) > 0) {
        printf("Server reaped child process: %d\n", wpid);
    };

    exit(0);
}

/*
Description:
    HostServer destructor.
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Calls server clean up function
*/
HostServer::~HostServer() {
    _cleanup();
}

/* 
Description:
    Blocks SIGCHLD signal. Primarily used to preserve atomicity with respect to _childProcesses list.
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Blocks SIGCHLD
*/
void HostServer::_blockSigChld() {
    /* want this process to be atomic with respect to SIGCHILD */
    struct sigaction;
    sigset_t new_mask;
    /* initialize new_mask*/
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGCHLD);
    /* block SIGCHLD */
    sigprocmask(SIG_BLOCK, &new_mask, nullptr);
}

/* 
Description:
    Unblocks SIGCHLD signal. 
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Unblocks SIGCHLD
    If not unblocked, will prevent the reaping of dead child processes (important because PID table is finite on machines)
*/
void HostServer::_unblockSigChld() {
    /* want this process to be atomic with respect to SIGCHILD */
    struct sigaction;
    sigset_t new_mask;
    /* initialize new_mask*/
    sigemptyset(&new_mask);
    sigaddset(&new_mask, SIGCHLD);
    /* unblock SIGCHLD */
    sigprocmask(SIG_UNBLOCK, &new_mask, nullptr);
}