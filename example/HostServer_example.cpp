#include "HostServer.hpp"
#include "TerminalInput.hpp"

/* function to be used by server when accepting a new connection */
int serverResponseFunction (int newSocket) {
    int valread;
    char buffer[1024] = {0};
    char* hello = "Goodbye from server";
    valread = read(newSocket, buffer, 1024);
    printf("%s\n", buffer);
    send(newSocket, hello, strlen(hello), 0);
    printf("Goodbye message sent; Sleeping for 10 seconds now\n");
    sleep(10);
    printf("Done sleeping\n");
    return 0;
}

int main (int argc, char **argv) {

    HostServer* h_inst;
    printf("Starting Host Server\n");
    if (argc == 2) {
        /* use ip address specified by the user*/
        string ip_addr = argv[1];
        h_inst = new HostServer(ip_addr);
    }
    else if (argc == 3) {
        /* use ip address and port number specified by the user */
        string ip_addr = argv[1];
        int port_no = atoi(argv[2]);
        h_inst = new HostServer(ip_addr, port_no);
    }
    else {
        /* initializes server with default configuration */
        h_inst = new HostServer();
    }   
    /* display ip address and port number of the server */
    h_inst->displayInfo();
    /* set the response function used when a connection is accepted by the server */
    h_inst->setNewResponseCallback(&serverResponseFunction);
    /* start running the server */
    h_inst->initServer();

    /* destroy server instance */
    delete h_inst;

    return 0;
}