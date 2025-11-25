#include "TerminalInput.hpp"

/*
Description:
    Prints the machine number and Grep output of the machine.x.log file for VM number x.
Inputs:
    string grepCmd -- grep command with options and expression
Ouputs:
    None
Returns:
    0 -- successful
    -1 -- failed
Effects:
    Uses pipe to call grep command
    Reads machine.x.log file
*/
int printLocalGrep(string grepCmd, int this_machine_no, FILE* save_file, bool display /* =true */) {
        
    int line_count = 0;

    /* append the machine specific log file path */
    string localLogFile = " ../../log_files/machine."+to_string(this_machine_no)+".log";
    string outputFile = "../../log_files/machine."+to_string(this_machine_no)+".output_log";
    string full_grep_cmd = grepCmd + localLogFile;

    /* system execute grep command */
    FILE *fp = popen(full_grep_cmd.c_str(), "r");
    FILE *output_fp = fopen(outputFile.c_str(), "w+"); // read and write, file does not have to exit
    if (fp == nullptr) {
        printf("Failed to use grep command. Make sure grep or the local log file exists.\n");
        return -1;
    }
    if (output_fp == nullptr) {
        printf("Failed to create ouput file for local VM's grep output\n");
    }

    /* print the machine number */
    printf("\033[0;34m");
    printf("On machine %d\n", this_machine_no);
    printf("\033[0m");

    /* display grep output */
    char buf[1024];
    while(fgets(buf, 1024, fp)) {
        if (display) printf("%s", buf);

        fwrite(buf, sizeof(char), strlen(buf), output_fp);

        if (save_file != nullptr) {
            /* if given a file pointer, write to it */
            fwrite(buf, sizeof(char), strlen(buf), save_file);
        }
    }

    fclose(fp);

    /* count the number of lines in the file */
    fseek(output_fp, 0, SEEK_SET); // set pointer back to beginning of file
    int ch;
    while (EOF != (ch=getc(output_fp))) {
        if ('\n' == ch) {
            ++line_count;
        }
    }
    fclose(output_fp);

    return line_count;
}

/*
Description:
    Prints and save the output from other VMs if a file pointer is given.
Inputs:
    int machine_no -- the machine number whose output should be printed/saved
    FILE* save_file -- if given, writes to the file
Outputs:
    None
Returns:
    -1 -- on failure
    int line_count -- number of lines in the file
Effects:
    Prints to the terminal and temporarily changes the terminal color. 
*/
int printOtherVMOutputs(int machine_no, FILE* save_file, bool display /*=true */) {
    string recievedLogFile = "../../log_files/machine."+to_string(machine_no)+".output_log";
    int line_count = 0;

    /* print the machine number */
    printf("\033[0;34m");
    printf("On machine %d\n", machine_no);
    printf("\033[0m");

    FILE *fp = fopen(recievedLogFile.c_str(),"r");
    char buf[1024];

    if (fp == nullptr)
        return -1;

    /* count the number of lines in the file */
    int ch;
    while (EOF != (ch=getc(fp))) {
        if ('\n' == ch) {
            ++line_count;
        }
    }

    /* reset the file pointer and print/save the file */
    fseek(fp, 0, SEEK_SET);
    while (fgets(buf, 1024, fp) != nullptr) {
        if (display) printf("%s", buf);

        if (save_file != nullptr) {
            /* if given a file pointer, write to it */
            fwrite(buf, sizeof(char), strlen(buf), save_file);
        }
    }

    return line_count;
}

/*
Description:
    Sends the output of the requested grep command to the client server.
Inputs:
    int newSocket -- the socket connection
    int this_machine_no -- the machine number of the local host server
Outputs:
    None
Returns:
    -1 -- on failure
    0 -- on success
Effects:
    Closes the socket connection.
    Greps local log file.
*/
int sendGrepToClient(int newSocket, int this_machine_no, bool display) {

    if (display) printf("Reading grep from client\n");
    char receive_buffer[1024];
    int bytes = read(newSocket, receive_buffer, 1024);

    /* error with reading from tcp */
    if (bytes < 0)
        return -1;

    /* create a string based off the received tcp message */
    string reqGrepCmd(receive_buffer);

    /* append the machine specific log file path */
    string localLogFile = " ../../log_files/machine."+to_string(this_machine_no)+".log";
    string full_grep_cmd = reqGrepCmd + localLogFile;

    /* system execute grep command */
    if (display) printf("Creating grep command: %s\n", full_grep_cmd.c_str());
    FILE *fp = popen(full_grep_cmd.c_str(), "r");
    if (fp == nullptr)
        return -1;
    char send_buffer[1024];

    /* send grep output */
    // printf("Sending grep output to client\n");
    while(fgets(send_buffer, 1024, fp)) {
        /* notice that we use strlen because send_buffer may not the maximum 1024 characters */
        if (display) printf("%s", send_buffer);
        send(newSocket, send_buffer, strlen(send_buffer), 0);
    }
    /* send null character to indicate that VM has finished sending */
    send(newSocket, "\0", 1, 0);

    /* close file pointer to log file */
    fclose(fp);

    // printf("Closing connection and returning\n");
    /* closing a socket will cause read() on client to return 0 */
    close(newSocket);

    return 0;
}

/* 
Description:
    Sends the grep command that the local client VM wants to query from all other servers.
Inputs:
    int client_fd -- the client socket file descriptor
    string grep_cmd -- the grep command to query
Outputs:
    None
Returns:
    -1 -- on failure
    0 -- on success
Effects:
    None
*/
int sendGrepFromClientToServer(int client_fd, string grep_cmd) {

    // send the grep command to other VM
    string term_grep_cmd = grep_cmd + '\0'; // grep cmd with null character
    if (send(client_fd, term_grep_cmd.c_str(), term_grep_cmd.length(), 0) < 0) {
        return -1;
    }

    return 0;
}

/*
Description:
    Using a socket, reads the output from the queried host server to the local client VM.
    The output is saved as a local file.
Inputs:
    int client_fd -- the client socket file descriptor
    int client_no -- the machine number of the VM sending its output
Outputs:
    None
Returns:
    -1 -- on failure
    0 -- on success
Effects:
    Creates a temporary output file from the host server. If one exists, it deletes it and replaces
    it with a new file. 
*/
int clientReadFromServer(int client_fd, int client_no){
    string newLogfile = "../../log_files/machine."+to_string(client_no)+".output_log";

    FILE *fp = fopen(newLogfile.c_str(),"w");

    if (fp == nullptr) {
        printf("Could not create file: %s\n", newLogfile.c_str());
        printf( "Error code opening file: %d\n", errno );
        printf( "Error opening file: %s\n", strerror( errno ) );
        return -1;
    }

    char receive_buffer[1024];
    int readBytes;

    /* reads data from server */
    while(1){
        
        readBytes=read(client_fd, receive_buffer, 1024);

        if (readBytes < 0) {
            /* socket error */
            fclose(fp);
            return -1;
        }
        else if (readBytes == 0) {
            /* tcp connection was closed */
            // printf("Connection was closed by host server\n");
            break;      
        }  

        if (receive_buffer[readBytes - 1] == '\0') {
            /* server intentionally sent the null character to end communication */

            /* write the buffer except the null character */
            // printf("Host server sent null character\n");
            fwrite(receive_buffer, sizeof(char), readBytes-1, fp);
            break;
        }
        else {
            /* null character not received from server, write entire buffer to file */
            fwrite(receive_buffer, sizeof(char), readBytes, fp);
        }

    }

    fclose(fp);

    return 0;

}