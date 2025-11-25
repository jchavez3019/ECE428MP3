#include "HelperLibrary.hpp"
#include "ClientServer.hpp"
#include "HostServer.hpp"
#include "TerminalInput.hpp"
#include <cstdio>
#include <sys/types.h>

int main (int argc, char **argv) {

    /* pointers to client and host servers */
    ClientServer* c_inst;
    HostServer* h_inst;

    /* get log file configurations */
    VMConfigSettings vm_obj = readVMjson();

    printf("Starting Host Server\n");
    h_inst = new HostServer(vm_obj);

    /* display ip address and port number of the server */
    h_inst->displayInfo();

    /* start the server in a separate process */
    pid_t child_pid, wpid;
    int wstatus;
    child_pid = fork();
    switch (child_pid)
    {
    case -1:
        /* code */
        perror("Failed to start server as a side process, terminating program\n");
        return -1;
        break;
    case 0:
        /* start running the server */
        printf("Server has started running on process %d\n", getpid());
        h_inst->initServer(); // this is a blocking function until it receives SIGALRM 
        exit(0);
        break;
    default:
        break;
    }

    printf("Starting Client Server\n");
    c_inst = new ClientServer(vm_obj);

    while (1) {

        /* get user input */
        string user_cmd;
        getline(cin, user_cmd);

        if ((user_cmd.find("quit") != std::string::npos) || user_cmd.find("q") != std::string::npos) {
            /* break out when user asks to quit */
            break;
        }

        /* print output from local VM */
        // printf("Received command from user: %s\n", user_cmd.c_str());
        // printLocalGrep(user_cmd, vm_obj.my_machine_no);
        // printf("Finished printing local grep file\n");

        /* query other VM's and print their output */
        printf("Starting query on other VMs\n");
        c_inst->queryVMs(user_cmd);
        printf("Done working with user command: %s\n", user_cmd.c_str());

    }

    /* want to send SIGALRM to kill the server */
    printf("Cleaning up the server\n");
    int sig_status = kill(child_pid, SIGALRM);
    switch (sig_status)
    {
    case EPERM:
        /* code */
        printf("Failed to send SIGALRM to PID: %d due to permissions\n", child_pid);
        break;
    case ESRCH:
        printf("Failed to send SIGALRM to PID: %d due to the PID being nonexistent\n", child_pid);
        break;
    default:
        printf("SIGALRM successfully sent to the server process\n");
        break;
    }

    /* wait for the server process to hang up */
    while ((wpid = wait(&wstatus)) > 0) {
        printf("Host Server with pid %d has hung up\n", wpid);
    }

    if (wpid == child_pid) {
        printf("Server has successfully stopped\n");
    }

    printf("Ending Client Server\n");
    delete c_inst;
    printf("Program terminated gracefully\n");
    return 0;
}