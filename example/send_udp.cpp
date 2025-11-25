// Client side implementation of UDP client-server model
#include <bits/stdc++.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include  <netdb.h>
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
    const char *hello = "Hello from client";
    struct sockaddr_in     servaddr;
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
       
    // Filling server information
    servaddr.sin_family = AF_INET;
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
       
    int n;
    socklen_t len;
    faultdetection::MemberList send_proto;
    send_proto.set_msg_header(0);
    printf("Enter num entries\n");
    string user_cmd;
    getline(cin, user_cmd);
    int num_entries = atoi(user_cmd.c_str());
    for (int i = 1; i <= num_entries; i++) {
        faultdetection::MemberList_MLEntry* ml_entry = send_proto.add_entries();

        printf("\nEntry %d | Enter VM Num: \n", i);
        getline(cin, user_cmd);
        int vm_no = atoi(user_cmd.c_str()) & 0x000000FF;

        printf("\nEntry %d | Enter Port Num: \n", i);
        getline(cin, user_cmd);
        int port_no = atoi(user_cmd.c_str()) & 0x0000FFFF;
        int vm_port = (vm_no << 16) | port_no;
        ml_entry->set_vm_port(vm_port);

        printf("Entry %d | Enter Heartbeat: \n", i);
        getline(cin, user_cmd);
        ml_entry->set_heartbeat(atoi(user_cmd.c_str()));

        printf("Entry %d | Enter status: \n", i);
        getline(cin, user_cmd);
        ml_entry->set_status(atoi(user_cmd.c_str()));

        time_t timestamp = time(nullptr);
        char* timestamp_str = ctime(&timestamp);
        printf("Entry %d | Timestamp will be %s\n", i, timestamp_str);
        ml_entry->set_init_time((long int)timestamp);
    }    
    string send_proto_str;
    send_proto.SerializeToString(&send_proto_str);
    printf("UDP Message is %ld bytes with %d entries\n", send_proto_str.length(), send_proto.entries_size());
    sendto(sockfd, send_proto_str.c_str(), send_proto_str.length(),
        MSG_CONFIRM, (const struct sockaddr *) &servaddr, 
            sizeof(servaddr));

    close(sockfd);
    return 0;
}