
// Server side implementation of UDP client-server model
#include <bits/stdc++.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <ctime>
#include "membershiplist.pb.h"
   
#define PORT     8080
#define MAXLINE 1024

using namespace std;

// Driver code
int main() {

    GOOGLE_PROTOBUF_VERIFY_VERSION;

    int sockfd;
    char buffer[MAXLINE];
    struct sockaddr_in servaddr, cliaddr;
    int opt = 1;
       
    // Creating socket file descriptor
    if ( (sockfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ) {
        perror("socket creation failed");
        exit(EXIT_FAILURE);
    }

    // Forcefully attaching socket to the port 8080
    if (setsockopt(sockfd, SOL_SOCKET,
                   SO_REUSEADDR | SO_REUSEPORT, &opt,
                   sizeof(opt))) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }
       
    memset(&servaddr, 0, sizeof(servaddr));
    memset(&cliaddr, 0, sizeof(cliaddr));
       
    // Filling server information
    servaddr.sin_family    = AF_INET; // IPv4
    servaddr.sin_port = htons(PORT);

    /* get the ip address of the other VM by host name (IP's are not static amongst VMs)*/
    struct hostent *host_entry;
    host_entry = gethostbyname("fa23-cs425-8901.cs.illinois.edu");
    const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));
    // Convert IPv4 and IPv6 addresses from text to binary
    // form
    if (inet_pton(AF_INET, curr_ip, &servaddr.sin_addr)
        <= 0) {
        printf("\nInvalid address/ Address not supported \n");
        exit(1);
        // return -1;
    }
       
    // Bind the socket with the server address
    if ( bind(sockfd, (const struct sockaddr *)&servaddr, 
            sizeof(servaddr)) < 0 )
    {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }
       
    socklen_t len;
    int n;
    len = sizeof(cliaddr);  //len is value/result    

    n = recvfrom(sockfd, (char *)buffer, MAXLINE, 
            MSG_WAITALL, ( struct sockaddr *) &cliaddr,
            &len);
    faultdetection::MemberList rec_proto;
    string rec_str(buffer, n);
    rec_proto.ParseFromString(rec_str);
    printf("Received %d bytes\n", n);
    int num_entries = rec_proto.entries_size();
    printf("After parsing, there are %d entries\n", num_entries);
    for (int i = 0; i < num_entries; i++) {
        faultdetection::MemberList_MLEntry ent = rec_proto.entries(i);
        time_t timestamp = (time_t)ent.init_time();
        char* timestamp_str = ctime(&timestamp);
        int vm_no = ent.vm_port() >> 16;
        int port_no = ent.vm_port() & 0x0000FFFF;
        printf("Entry: %d | VM: %d, Port: %d, Heartbeat: %d, Running: %d, timestamp: %s\n", i+1, vm_no, port_no, ent.heartbeat(), ent.status(), timestamp_str);
    }

    return 0;
}