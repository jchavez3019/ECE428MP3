#include "ClientServer.hpp"

/*
Description:
    Initializes a client server with a json configuration object.
Inputs:
    VMConfigSettings_t vm_obj -- holds the contents of the local config.json object
Ouputs:
    None
Returns:
    None
Effects:
    Instantiates client server object
*/
ClientServer::ClientServer(VMConfigSettings_t vm_obj) {
    _vm_configs = vm_obj;
    _this_machine_no = vm_obj.my_machine_no;
    _num_machines = vm_obj.num_machines;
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
   need to add...
*/
int ClientServer::queryVMs(string grep_cmd, bool display /* =true */){


    // receive command from terminal
    // every loop is a instance to deal with an command

    // PID of newly generated child
    int childPID;
    vector<int> allPIDs;
    vector<int> statuses;
    vector<int> other_vm_no;
    int first_pid = 0;

    // printf("Query about to be done on %d machines except machine %d\n", _num_machines, _this_machine_no);

    /* check if the command has flag -c/-i/-n so that it can be changed to -cH*/
    string c_flag = "-c";
    string i_flag = "-i";
    string n_flag = "-n";
    string E_flag = "-E";
    string e_flag = "-e";
    string v_flag = "-v";
    string A_flag = "-A";
    int c_flag_pos;
    if (((c_flag_pos = grep_cmd.find(c_flag, 4)) != string::npos) || 
    (grep_cmd.find(i_flag, 4) != string::npos) || 
    (grep_cmd.find(n_flag, 4) != string::npos) || 
    (grep_cmd.find(E_flag, 4) != string::npos) || 
    (grep_cmd.find(e_flag, 4) != string::npos) || 
    (grep_cmd.find(v_flag, 4) != string::npos) ||
    (grep_cmd.find(A_flag, 4) != string::npos)) {
        grep_cmd += " -H ";
    }

    /* start counter to check latency */
    auto beg = high_resolution_clock::now();

    for (int i = 0; i < _num_machines; i++) {

        /* do not want to connect to self */
        if (_this_machine_no - 1 == i)
            continue;

        // handles forking decision logic
        switch (childPID = fork()){
            case -1:{
                // error with the fork
                perror("server fork error");
                return -1;
            }
            case 0:{

                // printf("ClientServer Started new child process %d\n", getpid());

                // child process handles the cmd
                int client_fd, status, valread;
                struct sockaddr_in serv_addr;

                // set up socket
                if ((client_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
                    printf("\n Socket creation error \n");
                    exit(1);
                    // return -1;
                }

                serv_addr.sin_family = AF_INET;
                serv_addr.sin_port = htons(_vm_configs.all_port_no[i]);

                /* get the ip address of the other VM by host name (IP's are not static amongst VMs)*/
                string curr_host_name = _vm_configs.all_host_names[i];
                struct hostent *host_entry;
                host_entry = gethostbyname(curr_host_name.c_str());
                const char* curr_ip = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));

                // Convert IPv4 and IPv6 addresses from text to binary
                // form
                if (inet_pton(AF_INET, curr_ip, &serv_addr.sin_addr)
                    <= 0) {
                    printf("\nInvalid address/ Address not supported \n");
                    exit(1);
                    // return -1;
                }

                // begin connect
                if ((status
                        = connect(client_fd, (struct sockaddr*)&serv_addr,
                                sizeof(serv_addr)))
                    < 0) {
                    printf("\nConnection Failed \n");
                    // return -1;
                    exit(1);
                }

                /* send grep command to other machine */
                // printf("Sending grep command from machine %d to machine %d\n",_this_machine_no, i+1);
                if (sendGrepFromClientToServer(client_fd, grep_cmd) < 0) {
                    exit(1);
                }
                
                // begin read log file from other VM
                // printf("Reading grep output from machine %d\n", i+ 1);
                int c_status = clientReadFromServer(client_fd,i + 1);
                if (c_status != 0) {
                    printf("Failed to read grep output from machine %d\n", i+1);
                    exit(1);
                }

                /* close the socket and exit with status code */
                close(client_fd);
                exit(0);

                break;
            }
            default:
                
                if (first_pid == 0) {
                    /* if this is the first process we have created, instantiate a process group */
                    first_pid = childPID;
                    setpgid(first_pid, 0);
                }
                else {
                    /* add the new child to the existing process group */
                    setpgid(childPID, first_pid);
                }

                // parent, move on

                allPIDs.push_back(childPID);
                statuses.push_back(-1);
                other_vm_no.push_back(i+1);
                // printf("ClientServer Child %d was added to list\n", childPID);

                continue;
    
        }
    }

    /* wait for all children to terminate and collect their statuses */
    // printf("Client waiting on %d processes\n", allPIDs.size());
    int wpid, status;
    while((wpid = waitpid(-first_pid, &status, 0)) > 0){

        // printf("Collected client process with pid %d\n", wpid);

        /* record status for the child */
        for (int i = 0; i < allPIDs.size(); i++) {
            if (allPIDs[i] == wpid) {
                statuses[i] = status;
            }
        }

    }

    /* print/save the grep output recieved from all other VMs and query the current VM*/
    int curr_status_idx = 0;
    string finalOutputLogFile = "../../log_files/total_grep_output.log";
    vector<tuple<int,int>> grep_line_counts;

    FILE *total_fp = fopen(finalOutputLogFile.c_str(),"w");

    if (total_fp == nullptr) {
        printf("Could not create file: %s\n", finalOutputLogFile.c_str());
        printf( "Error code opening file: %d\n", errno );
        printf( "Error opening file: %s\n", strerror( errno ) );
        return -1;
    }

    int curr_line_count;
    for (int i = 1; i <= _num_machines; i++) {

        if (other_vm_no[curr_status_idx] == i) {

            /* check the status of the remote VM and print/save its output */

            if (statuses[curr_status_idx] == 0) {
                /* child was successful, print its output */
                curr_line_count = printOtherVMOutputs(other_vm_no[curr_status_idx], total_fp, display);
                grep_line_counts.push_back(tuple<int,int>(other_vm_no[curr_status_idx], curr_line_count));
            }
            else {
                printf("Output for VM %d was not successful\n", other_vm_no[curr_status_idx]);
            }

            curr_status_idx++;
        }
        else if (i == _this_machine_no) {
            /* if the VM is this current one, print/save its output */
            curr_line_count = printLocalGrep(grep_cmd, _this_machine_no, total_fp, display);
            grep_line_counts.push_back(tuple<int,int>(_this_machine_no, curr_line_count));
        }

    }

    fclose(total_fp);

    /* stop the timer now that all outputs have been recieved and saved/displayed */
    auto end = high_resolution_clock::now();

    /* print the line counts for each machine that was successful including the local VM */
    int total_count = 0;
    if (c_flag_pos != string::npos) {
        string total_output_filename = "../../log_files/total_grep_output.log";
        string sub_str = ".log:";
        ifstream total_output_file(total_output_filename);
        string str;
        while (getline(total_output_file, str)) {
            auto pos = str.find(sub_str);
            if (pos == string::npos) {
                perror("Did not count for file using -c flag command\n");
                continue;
            }
            
            total_count += atoi(&str[pos + sub_str.length()]);
        }
    }
    else {
        for (int i = 0; i < grep_line_counts.size(); i++) {
            printf("VM %d had a count of %d\n", get<0>(grep_line_counts[i]), get<1>(grep_line_counts[i]));
            total_count += get<1>(grep_line_counts[i]);
        }
    }

    printf("Total count from all VMs is %d\n", total_count);
    auto duration = duration_cast<std::chrono::milliseconds>(end - beg);
    auto duration_sec = duration_cast<std::chrono::seconds>(end - beg);
    std::cout << "Elapsed Time: " << duration.count() << " milliseconds(" << duration_sec.count() << " seconds)" << endl;
    return 0;
    
}

/*
Description:
    ClientServer destructor.
Inputs:
    None
Outputs:
    None
Returns:
    None
Effects:
    Calls server clean up function
*/
ClientServer::~ClientServer() {
    _clean_up();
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

*/
void ClientServer::_clean_up(){
    
}