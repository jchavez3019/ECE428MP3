#include "sdfs_class.hpp"

/*
Description:
    send put request from user vm to leader
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::request_put_command(string localFilename, string sdfsFilename){

    fd_logger->info("PUT: Client {} is requesting to leader {} to put local file {} into sdfs file {}", _machine_no, _leader_no, localFilename, sdfsFilename);
    fd_logger->flush();

    // send tcp message to leader using tcp socket
    // header: request_put
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_put;
    tcp_msg_hdr.filename_size = strlen(sdfsFilename.c_str());
    tcp_msg_hdr.filedata_size = sizeof(int);

    /* save the names globally in the private class */
    _cur_filename = localFilename;
    _cur_sdfs_filename = sdfsFilename;

    // send the message with filename length
    int client_fd;
    //leader_no
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("request put form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_put send tcp message error\n");
    }

    // begin send the sdfsfile name
    send(client_fd, sdfsFilename.c_str(), strlen(sdfsFilename.c_str()), 0);

    int client_vm = _machine_no; // this machine is the client for the command
    // begin send the user vm
    send(client_fd,&client_vm,sizeof(int), 0);

    close(client_fd);

    fd_logger->info("PUT: Client has sent tcp message header, sdfs filename, and vm number to leader");
    fd_logger->flush();

    /* block waiting for the put command to complete */
    /* waits for command to finish and immediately releases the lock if it has */
    {
        unique_lock<mutex> lock(command_mutex);
        done_command = 0;
        current_command_condition.wait(lock, [this] {
            return done_command;
        });
    }

    printf("CLIENT Has left condition variable\n");

    fd_logger->info("PUT: Completed put. Returning control back to user for next command");

    return 0;

}

/*
Description:
    user vm receives put request from file owner
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
void SDFSClass::_client_handle_put(int newsocket){
    // send the local file to file owner
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = send_put_file;
    tcp_msg_hdr.filename_size = strlen(_cur_sdfs_filename.c_str());

    // read file from local
    FILE* file_put = fopen(_cur_filename.c_str(), "rb");
    if (file_put == NULL)
    {
        printf("Could not open file to send.");
        _raise_condition();
        return;
    }
    /* gets size of the file and puts the seek pointer back to the beginning of the file */
    fseek(file_put, 0, SEEK_END); // seek to end of file
    uint64_t file_size = ftell(file_put); // get current file pointer
    fseek(file_put, 0, SEEK_SET); 
 
    tcp_msg_hdr.filedata_size = file_size;

    /* sending tcp header back to file owner */
    if(send(newsocket,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("ERROR sending tcp header back to file owner in client_handle_put\n");
        _raise_condition();
        fclose(file_put);
        return;
    }

    /* sending the filename back */
    if(send(newsocket, _cur_sdfs_filename.c_str(), strlen(_cur_sdfs_filename.c_str()), 0) < 0) {
        perror("ERROR sending file name back to file owner in client_handle_put\n");
        _raise_condition();
        fclose(file_put);
        return;
    }

    fd_logger->info("PUT: Client has responded back to file owner file tcp header, filename size {}, and filedata size {}", _cur_sdfs_filename.length(), file_size);
    fd_logger->flush();

    /* sending the file data */
    printf("Starting file read and send to file owner from client\n");

    int readByte;
    char filebuf [MSS];
    while((readByte = fread(filebuf, sizeof(char), MSS, file_put)) > 0){
        if(send(newsocket, filebuf, readByte, 0) < 0) {
            perror("ERROR: Send failed midway through file send from client\n");
            _raise_condition();
            fclose(file_put);
            return;
        } 
    }
    printf("client sent the file successful\n");

    fclose(file_put);

    /* close connection with the file owner */
    close(newsocket);

    /* signal main application that the command has finished */
    _raise_condition();
    
    return;
}

/*
Description:
    file owner receives redirect_put() and send put request to user vm 
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
void SDFSClass::_host_handle_put(int new_socket, uint32_t filename_size, uint64_t filedata_size){
    int ignore_bytes;
    // send the put request to local file owner(user vm)
    tcp_message_header_t tcp_msg_hdr;
    tcp_message_header_t recv_tcp_hdr;
    tcp_msg_hdr.header = askfor_put;

    string sdfsfilename(filename_size, ' ');
    int client_vm;
    ignore_bytes = read(new_socket, &sdfsfilename[0], filename_size);
    ignore_bytes = read(new_socket, &client_vm, filedata_size);

    /* close connection with the leader */
    close(new_socket);

    fd_logger->info("PUT: This vm {} is the file owner for sdfs file {}. Client is {}", _machine_no, sdfsfilename, client_vm);
    fd_logger->flush();

    // send the message
    int client_fd;
    // user vm no
    if (_form_outgoing_tcp_connection(client_vm, client_fd)<0){
        perror("handle put form outgoing tcp fail\n");
        return;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("handle_put send tcp message error\n");
    }

    fd_logger->info("PUT: For sdfs filename {}, we have sent message 'askfor_put' to the client {} from fileowner {}. Expecting file in same tcp connection", sdfsfilename, client_vm, _machine_no);

    // in the same tcp connection we receive file
    // begin receiving filename size and filedata size
    ignore_bytes = read(client_fd,&recv_tcp_hdr,sizeof(recv_tcp_hdr));

    char readBuf[1024];
    string filename(recv_tcp_hdr.filename_size, ' ');

    /* sends do not include EOF */
    uint64_t readBytesLeft = recv_tcp_hdr.filedata_size;

    // receive the filename
    ignore_bytes = read(client_fd, &filename[0], recv_tcp_hdr.filename_size);
    /* compare the sdfs filename from the client and the leader */
    if (filename != sdfsfilename) {
        perror("filenames from leader and client do not match in _host_handle_put\n");
    }

    FILE* read_putfile = nullptr;
    string file_destination = "../../sdfsfiles/" + filename;
    read_putfile = fopen(file_destination.c_str(),"w"); 

    printf("Starting to read file from client to this file owner, expecting %ld bytes\n", readBytesLeft);

    // receive the filedata
    while(readBytesLeft>0){
        int read_size = read(client_fd, readBuf, sizeof(readBuf));
        // printf("HOST/FILEOWNER: read %d bytes and string %s\n", read_size, readBuf);
        fwrite(readBuf,sizeof(char),read_size,read_putfile);
        readBytesLeft -= read_size;
    }

    fclose(read_putfile);

    /* close the connection with the client after receiving the file */
    close(client_fd);

    printf("Host done reading from client and closed tcp\n");

    fd_logger->info("PUT: Received sdfs filename {} in its entirety and was saved. Informing the leader\n", sdfsfilename.c_str());

    // received all the filedata, begin send the ack to leader
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("handle put form outgoing tcp fail\n");
        return;
    }

    tcp_msg_hdr.header = ack_put;
    // there need to redesign
    tcp_msg_hdr.filename_size = strlen(filename.c_str());
    tcp_msg_hdr.filedata_size = sizeof(int);

    printf("File owner sending ACK_PUT back to leader\n");

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("handle_put send tcp message error\n");
    } 

    // send the filename
    if(send(client_fd,&filename[0],strlen(filename.c_str()),0) < 0) {
        perror("ERROR: Could not send file name back to leader\n");
    }

    int fileowner = _machine_no;
    // send the fileowner
    if(send(client_fd,&fileowner,sizeof(int), 0) < 0) {
        perror("ERROR: could not send vm number back to leader\n");
    }

    /* close connection with leader */
    close(client_fd);

    fd_logger->info("PUT: Finished handling sdfs filename {} and sent 'ack_put' to the leader. Ending thread job\n", sdfsfilename);
    fd_logger->flush();

    return;
}

int SDFSClass::request_get_command(string sdfsFilename, string localFilename){
    fd_logger->info("GET: Client {} is requesting to leader {} to get sdfs file {} to local file {}", _machine_no, _leader_no, sdfsFilename, localFilename);
    fd_logger->flush();

    // send tcp to leader, header: request_get
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_get;
    tcp_msg_hdr.filename_size = strlen(sdfsFilename.c_str());
    tcp_msg_hdr.filedata_size = sizeof(int);

    // save the names
    _cur_filename = localFilename;
    _cur_sdfs_filename = sdfsFilename;

    // send the message with filename length and machine_no length
    int client_fd;
    //leader_no
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("request get form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_get send tcp message error\n");
    }

    // begin send the sdfsfile name
    send(client_fd, sdfsFilename.c_str(), strlen(sdfsFilename.c_str()), 0);

    int client_vm = _machine_no; // this machine is the client for the command
    // begin send the user vm
    send(client_fd,&client_vm,sizeof(int), 0);

    bool ifFulfill = false;

    int ignore_bytes = read(client_fd, &ifFulfill, sizeof(ifFulfill));

    // close the tcp connnection after leader tell whether to fulfill the get request(if sdfsfile exist)
    close(client_fd);

    // file don't exist or there is delete in job queue, return
    if(!ifFulfill){
        fd_logger->info("GET: Client get request cannot be fulfill");
        fd_logger->flush();
        // print to terminal
        printf("Bad request, sdfsfile don't exist\n");
        return 0;
    }

    fd_logger->info("GET: Client has sent tcp message header, sdfs filename, and vm number to leader");
    fd_logger->flush();

    /* block waiting for the get command to complete */
    /* waits for command to finish and immediately releases the lock if it has */
    {
        unique_lock<mutex> lock(command_mutex);
        done_command = 0;
        current_command_condition.wait(lock, [this] {
            return done_command;
        });
    }

    fd_logger->info("GET: Completed put. Returning control back to user for next command");
    fd_logger->flush();
    return 0;
}

int SDFSClass::_client_handle_get(int new_socket, uint32_t filename_size, uint64_t filedata_size, bool multiread_mode){

    int ignore_bytes;
    string sdfsfilename(filename_size, ' ');
    char readBuf[1024];

    uint64_t readBytesLeft = filedata_size;
    
    // read the sdfsfilename from file owner or replicas
    ignore_bytes = read(new_socket, &sdfsfilename[0], filename_size); 

    // compare the sdfs filename and current sdfs filename
    if( !multiread_mode && sdfsfilename != _cur_sdfs_filename){
        perror("filenames from file owner or replica do not match with current sdfsfile in _client_handle_get\n");
    }

    fd_logger->info("GET: This vm {} is the user vm for receiving sdfs file {}. Client is {}", _machine_no, sdfsfilename);
    fd_logger->flush();

    FILE* read_getfile = nullptr;
    // write to local file
    string file_destination = _cur_filename;
    if(multiread_mode){
        file_destination = "../../localfiles/" + sdfsfilename;
    }
    read_getfile = fopen(file_destination.c_str(),"w"); 

    // receive the filedata
    while(readBytesLeft>0){
        int read_size = read(new_socket, readBuf, sizeof(readBuf));
        fwrite(readBuf,sizeof(char),read_size,read_getfile);
        readBytesLeft -= read_size;
    }

    fclose(read_getfile);
    // close the connection with the file owner or replica vms
    close(new_socket);

    if(multiread_mode)
        return 0;
    /* signal main application that the command has finished */
    {
        unique_lock<mutex> lock(command_mutex);
        done_command = 1;
    }
    current_command_condition.notify_one();
    return 0;
}

int SDFSClass::_host_handle_get(int new_socket, uint32_t filename_size, uint64_t filedata_size, bool multiread_mode){
    int ignore_bytes;
    // send the get request to local file owner(user vm, receive the sdfsfile)
    tcp_message_header_t tcp_msg_hdr;
    tcp_message_header_t recv_tcp_hdr;
    tcp_msg_hdr.header = askfor_get;
    tcp_msg_hdr.isMultiread = multiread_mode;

    string sdfsfilename(filename_size, ' ');
    int client_vm;
    ignore_bytes = read(new_socket, &sdfsfilename[0], filename_size);
    ignore_bytes = read(new_socket, &client_vm, filedata_size);

    /* close connection with the leader */
    close(new_socket);

    fd_logger->info("GET: This vm {} is the file owner for sdfs file {}. Client is {}", _machine_no, sdfsfilename, client_vm);
    fd_logger->flush();

    // read sdfsfile from local
    string file_destination = "../../sdfsfiles/" + sdfsfilename;
    FILE* file_put = fopen(file_destination.c_str(), "rb");
    if (file_put == NULL)
    {
        printf("Could not open file to send.");
        exit(1);
    }

    /* gets size of the file and puts the seek pointer back to the beginning of the file */
    fseek(file_put, 0, SEEK_END); // seek to end of file
    uint64_t file_size = ftell(file_put); // get current file pointer
    fseek(file_put, 0, SEEK_SET); 

    // change the header
    tcp_msg_hdr.filename_size = filename_size;
    tcp_msg_hdr.filedata_size = file_size;

    // send the message
    int client_fd;
    // user vm no
    if (_form_outgoing_tcp_connection(client_vm, client_fd)<0){
        perror("host handle get form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("host handle_get send tcp message error\n");
    }

    fd_logger->info("GET: For sdfs filename {}, we have sent message 'askfor_get' to the client {} from fileowner {}. Sending file in same tcp connection", sdfsfilename, client_vm, _machine_no);

    // send the sdfsfile name
    send(client_fd, sdfsfilename.c_str(), strlen(sdfsfilename.c_str()), 0);


    printf("Starting file read and send to client from file owner or replica\n");
    
    int readByte;
    char filebuf [MSS];
    while((readByte = fread(filebuf, sizeof(char), MSS, file_put)) > 0){
        if(send(client_fd, filebuf, readByte, 0) < 0) {
            perror("ERROR: Send failed midway through file send from client\n");
            fclose(file_put);
            return -1;
        } 
    }
    printf("client sent the file successful\n"); 

    fclose(file_put);
    // close the connection with user vm
    close(client_fd);

    fd_logger->info("GET: sent sdfs filename {} to the user vm. Informing the leader", sdfsfilename); 
 
    // sent all the filedata, begin send the ack to leader
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("handle put form outgoing tcp fail\n");
        return -1;
    }

    tcp_msg_hdr.header = ack_get;

    tcp_msg_hdr.filename_size = strlen(sdfsfilename.c_str());
    tcp_msg_hdr.filedata_size = sizeof(int);

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("host_handle_get send tcp message error\n");
    } 

    // send the filename
    if(send(client_fd,sdfsfilename.c_str(),strlen(sdfsfilename.c_str()),0) <0){
        perror("ERROR: Could not send file name back to leader\n");
    }

    int fileowner = _machine_no;
    // send the fileowner
    if(send(client_fd,&fileowner,sizeof(int), 0)<0){
        perror("ERROR: could not send vm number back to leader\n");
    }

    /* close connection with leader */
    close(client_fd);

    fd_logger->info("GET: Finished handling sdfs filename {} and sent 'ack_get' to the leader. Ending thread job", sdfsfilename);
    fd_logger->flush();

    return 0;
}

int SDFSClass::request_delete_command(string sdfsFilename){
    fd_logger->info("DELETE: Client {} is requesting to leader {} to delete sdfs file {}", _machine_no, _leader_no, sdfsFilename);
    fd_logger->flush();

    // send tcp message to leader
    // header: request_delete
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_put;
    tcp_msg_hdr.filename_size = strlen(sdfsFilename.c_str());

    // save the names globally but no need
    _cur_sdfs_filename = sdfsFilename;

    // send the message with filename length
    int client_fd;
    //leader_no
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("request put form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_put send tcp message error\n");
    }

    // begin send the sdfsfile name
    send(client_fd, sdfsFilename.c_str(), strlen(sdfsFilename.c_str()), 0);

    close(client_fd);

    fd_logger->info("DELETE: user complete delete request. Client has sent tcp message header, sdfs filename to leader");
    fd_logger->flush();

    return 0;
}

int SDFSClass::_handle_delete(int new_socket, uint32_t filename_size){

    int ignore_bytes;

    string sdfsfilename(filename_size, ' ');
    ignore_bytes = read(new_socket, &sdfsfilename[0], filename_size);

    // still connect with the leader

    fd_logger->info("DELETE: This vm {} is the file owner or replica vms for sdfs file {}", _machine_no, sdfsfilename);
    fd_logger->flush(); 

    string file_destination = "../../sdfsfiles/" + sdfsfilename;

    // check if remove successfully
    if(remove(file_destination.c_str())<0){
        perror("remove filename error");
    }

    fd_logger->info("DELETE: Deleted sdfs filename {}. Informing the leader", sdfsfilename);
 
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = ack_delete;
    tcp_msg_hdr.filename_size = strlen(sdfsfilename.c_str());
    tcp_msg_hdr.filedata_size = sizeof(int);

    // send the filename
    send(new_socket,sdfsfilename.c_str(),strlen(sdfsfilename.c_str()),0);

    int fileowner = _machine_no;
    // send the fileowner or replicas
    send(new_socket,&fileowner,sizeof(int), 0);

    close(new_socket);

    fd_logger->info("DELETE: Finished deleting sdfs filename {} and sent 'ack_delete' to the leader. Ending thread job", sdfsfilename);
    fd_logger->flush();

    return 0;
}


/*
Description:
    user vm connect to leader to ask for all machine addresses where this file is currently being stored
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::request_ls_command(string sdfs_filename){
    int ignore_bytes;
    // send the request ls to leader
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_list;
    tcp_msg_hdr.filename_size = sdfs_filename.length();

    // send the message with sdfsfilename size
    int client_fd;
    //leader_no
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("request ls form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_ls send tcp message error\n");
        close(client_fd);
        return -1;
    }

    // send the sdfsfilename
    if(send(client_fd, sdfs_filename.c_str(),sdfs_filename.length(),0) < 0) {
        perror("ERROR: could not send filename in <request_ls_command>\n");
        close(client_fd);
        return -1;
    }

    // deal with the message the leader sends
    tcp_message_header_t recv_hdr;

    ignore_bytes = read(client_fd, &recv_hdr, sizeof(recv_hdr));
    if (recv_hdr.header != send_list) {
        perror("WARNING: in <request_ls_command>, did not get back 'send_list' header but proceeding anyways\n");
    }

    /* read the 'filename' which will just be an integer */
    int lsStatus;
    ignore_bytes = read(client_fd, &lsStatus, recv_hdr.filename_size);

    /* if status is 1, file exists, else it does not */
    if (lsStatus) {
        /* keep reading until all data is received and print to terminal as well */
        uint64_t numBytesRead = recv_hdr.filedata_size;
        int bytesRead;
        char recvBuf[1024];
        while (numBytesRead > 0) {
            bytesRead = read(client_fd, recvBuf, sizeof(recvBuf));
            for (int b = 0; b < bytesRead; b++)
                printf("%c", recvBuf[b]);
            numBytesRead -= bytesRead;
        }
    }
    else {
        printf("Cannot ls: File does not exist\n");
    }

    close(client_fd);
    return 0;
}


int SDFSClass::request_multiread_command(string sdfsFilename, string vms){
    
    fd_logger->info("MULTI_READ_BEGIN request at client {}", _machine_no);
    fd_logger->flush();
    // sending all info about multiread to leader
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_multiread;
    tcp_msg_hdr.filename_size = sdfsFilename.length();
    tcp_msg_hdr.filedata_size = vms.length();

    // send the message to leader
    int client_fd;
    // leader_no
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("request multiread form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_multiread send tcp message error\n");
    }

    // begin send the sdfsfile name
    send(client_fd, sdfsFilename.c_str(), sdfsFilename.length(), 0);

    // send the string with vms id
    send(client_fd, vms.c_str(), vms.length(), 0);

    // receive the results from leader
    bool ifFulfill = false;

    int ignore_bytes = read(client_fd, &ifFulfill, sizeof(ifFulfill));
 
    close(client_fd);

    // file don't exist or there is delete in job queue, return
    if(!ifFulfill){
        fd_logger->info("MULTIREAD: Client multiread request cannot be fulfill");
        fd_logger->flush();
        // print to terminal
        printf("Bad request, sdfsfile don't exist\n");
        return 0;
    }

    return 0;



}

/*
Description:
    user vm send request store to target vm ask for all files addresses
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::request_store_command(int number){
    int ignore_bytes;
    // check the number
    if(number==_machine_no){
        struct dirent *de;  
  
        // opendir() returns a pointer of DIR type.  
        DIR *dr = opendir("../../sdfsfiles"); 
  
        if (dr == NULL)  // opendir returns NULL if couldn't open directory 
        { 
            printf("Could not open current directory" ); 
            return -1; 
        }

        printf("On machine: %d\n",_machine_no);
        while ((de = readdir(dr)) != NULL) 
            printf("%s\n", de->d_name); 

        closedir(dr);
        return 0;
    }

    // send the request store to target number vm
    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_store;

    // send the message
    int client_fd;
    
    if (_form_outgoing_tcp_connection(number, client_fd)<0){
        perror("request store form outgoing tcp fail\n");
        return -1;
    }

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_store send tcp message error\n");
        close(client_fd);
        return -1;
    }

    // receive the store file
    // first read the file length
    tcp_message_header_t recv_msg_hdr;
    ignore_bytes = read(client_fd,&recv_msg_hdr,sizeof(recv_msg_hdr));

    uint64_t readBytesLeft = recv_msg_hdr.filedata_size;

    string tar_filename = "../../sdfstempfiles/machine."+to_string(number)+".txt";

    FILE *fp = fopen(tar_filename.c_str(),"w");

    char read_Buf[1024];

    // write to file
    while(readBytesLeft>0){
        int read_size = read(client_fd, read_Buf, sizeof(read_Buf));
        fwrite(read_Buf,sizeof(char),read_size, fp);
        readBytesLeft-=read_size;
    } 
    
    fclose(fp);
    // output the filenames of target vm to terminal
    FILE* rp = fopen(tar_filename.c_str(),"r");
    char * lineBuf;
    size_t line_size = 0;
    size_t line_buf_size = 0;
    line_size = getline(&lineBuf, &line_buf_size, rp);
    printf("On machine: %d\n", number);
    while(line_size>0){
        printf("%s", lineBuf);
        line_size = getline(&lineBuf, &line_buf_size, rp); 
    }

    fclose(rp);

    close(client_fd);

    return 0;

}

/*
Description:
    user vm list all file address that is currently being stored and (send them back to the user vm)
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::_handle_store(int new_socket){
    // list all sdfs file in sdfs directory
    struct dirent *de;  
  
    // opendir() returns a pointer of DIR type.  
    DIR *dr = opendir("../../sdfsfiles"); 
  
    if (dr == NULL)  // opendir returns NULL if couldn't open directory 
    { 
        printf("Could not open current directory" ); 
        return 0; 
    } 

    // write to a new file named flienames
    FILE *fp = fopen ("../../sdfstempfiles/file_names.txt", "w");
  
    while ((de = readdir(dr)) != NULL) 
        fprintf(fp, "%s\n", de->d_name); 
  
    // send file names to user vm
    // first send the file length
    fseek(fp, 0, SEEK_END); // seek to end of file
    u_int64_t file_size = ftell(fp); // get current file pointer
    fseek(fp, 0, SEEK_SET);  

    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = handle_store; 
    tcp_msg_hdr.filedata_size = file_size;

    send(new_socket, &tcp_msg_hdr, sizeof(tcp_msg_hdr),0);

    char sendBuf[1024];

    // send the store name file data 
    while(fgets(sendBuf,MSS,fp)){
        send(new_socket, sendBuf,sizeof(sendBuf),0);
    } 

    closedir(dr);
    fclose(fp);

    return 1;

}

/*
Description:
    user vm grep log file from target vm
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
/* FIX */
int SDFSClass::request_grep_command(string grepCmd, int tar){
    // log path on each vm: ../../log_files/machine.n.log
    // check the vm number
    if(tar==_machine_no){
        // not print to terminal
        // printLocalGrep(grepCmd, tar, nullptr, false); // FIX
        return 0;
    }
    
    // connect to target vm ask for grep log file
    int client_fd;
    //leader_no
    if (_form_outgoing_tcp_connection(tar, client_fd)<0){
        perror("request put form outgoing tcp fail\n");
        return -1;
    }

    tcp_message_header tcp_msg_hdr;
    tcp_msg_hdr.header = request_grep;

    if(send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0)<0){
        perror("request_grep send tcp message error\n");
    }  

    // begin send the grep cmd
    // sendGrepFromClientToServer(client_fd, grepCmd);

    // receive the grep log
    // clientReadFromServer(client_fd, tar);

    close(client_fd);
}

int SDFSClass::request_local_grep_command(string grepCmd){

    //string local_log_file = " ../../log_files/machine."+to_string(_machine_no)+".log";
    FILE *fp = popen(grepCmd.c_str(), "r");

    int c;
    while ((c = fgetc(fp)) != EOF) {
        printf("%c", (char)c);
    }

    fclose(fp);
    
    return 0;

}

int SDFSClass::request_local_cat_command(string catCmd){

    //string local_log_file = " ../../log_files/machine."+to_string(_machine_no)+".log";
    FILE *fp = popen(catCmd.c_str(), "r");

    int c;
    while ((c = fgetc(fp)) != EOF) {
        printf("%c", (char)c);
    }

    fclose(fp);
    
    return 0;

}


/*
Description:
    target vm transfer local log file to user vm
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::_handle_grep(int newsocket){
    // receive the grep cmd
    // int results = sendGrepToClient(newsocket, _machine_no, false);
    int results = 0;
    return results;
}

/*
Description:
    file owner send replica to the other nodes
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with 
*/
int SDFSClass::_give_replica(int newsocket, uint32_t filename_size, uint64_t filedata_size){
    int ignore_bytes;
    // first receive the filename size and number of replica
    string filename(filename_size, '\n');
    int num_vms = filedata_size / sizeof(int);
    int replica_vms[num_vms];

    // receive the file name
    ignore_bytes = read(newsocket, &filename[0], filename_size); 
    // let filename as replica path
    string file_destination = "../../sdfsfiles/" + filename;
    printf("File onwer about to give replica\n");
    printf("File owner is giving file from path %s to replica\n", file_destination.c_str());
    FILE* file_replica = fopen(file_destination.c_str(), "rb");
    if (file_replica == NULL)
    {
        printf("Could not open file to send.");
        exit(1);
    }

    fseek(file_replica, 0, SEEK_END); // seek to end of file
    uint64_t file_size = ftell(file_replica); // get current file pointer
    fseek(file_replica, 0, SEEK_SET); 

    // read the replica vms
    ignore_bytes = read(newsocket, replica_vms, filedata_size);

    // close the tcp connection to leader
    close(newsocket);

    fd_logger->info("DUPLICATE: Recieved 'request_duplication' command from leader for sdfs file {}", filename);

    int client_fd;

    // send file to replica vms one by one
    for(int i=0;i<num_vms;i++){
        if (replica_vms[i] == 0) {
            printf("File owner %d cannot give replica to vm %d\n", _machine_no, 0);
            continue;
        }

        fd_logger->info("DUPLICATION: Beginning to send duplicate of sdfsfile {} to vm {} with header 'give_replica_file'", filename, replica_vms[i]);
        fd_logger->flush();

        /* resets file pointer */
        fseek(file_replica, 0, SEEK_SET); 

        // replica vm no
        if (_form_outgoing_tcp_connection(replica_vms[i], client_fd)<0){
            printf("give replica form outgoing tcp fail with vm %d\n", replica_vms[i]);
            fclose(file_replica);
            close(client_fd);
            return -1;
        }
        tcp_message_header tcp_msg_hdr;
        tcp_msg_hdr.header = give_replica_file;
        tcp_msg_hdr.filename_size = strlen(filename.c_str());
        tcp_msg_hdr.filedata_size = file_size;
        // send the filename size and filesize
        printf("FILE OWNER: sending sdfs file %s with filename sizse %ld and file data size %ld to vm %d\n", filename.c_str(), filename.length(), file_size, replica_vms[i]);
        send(client_fd, &tcp_msg_hdr, sizeof(tcp_msg_hdr),0);

        // send the filename
        send(client_fd,filename.c_str(),filename.length(),0);

        /* send file data */
        char sendBuf[MSS];
        int bytesRead;
        // send the filedata
        while((bytesRead = fread(sendBuf, sizeof(char), MSS, file_replica)) > 0){

            if(send(client_fd, sendBuf, bytesRead, 0) < 0) {
                perror("ERROR: Send failed midway through file send from client\n");
                fclose(file_replica);
                close(client_fd);
                return -1;
            }
        }

        /* close connection to replica */
        close(client_fd);
    

        fd_logger->info("DUPLICATION: Finished sending duplicate of sdfsfile {} to vm {}", filename.c_str(), replica_vms[i]);
        fd_logger->flush();
    }

    /*closes file descriptor to sdfs file */
    fclose(file_replica);
    
    return 1;
}

/*
Description:
    other vms receive file owner gives' replica
Inputs:
    None
Outputs:
    None
Returns:
    int EXIT_FAILURE -- failure with socket initialization
*/
int SDFSClass::_receive_replica(int newsocket, uint32_t filename_size, uint64_t filedata_size){
    int ignore_bytes;
    // read filename size from file owner
    string filename(filename_size, ' ');
    char readBuf[1024];

    uint64_t readBytesLeft = filedata_size;

    // let filename as read path
    // receive the filename
    ignore_bytes = read(newsocket, &filename[0], filename_size);
    FILE* read_putfile = nullptr;

    fd_logger->info("DUPLICATION: Receiving duplication order from file owner for file {} on vm {}, got filename size {} bytes and expecting filedata size %{} bytes\n", filename, _machine_no, filename_size, filedata_size);
    fd_logger->flush();
    printf("RECEIVE_REPLICA: Receiving duplication order from file owner for file %s on vm %d, got filename size %d bytes and expecting filedata size %ld bytes\n", filename.c_str(), _machine_no, filename_size, readBytesLeft);

    string file_dire = "../../sdfsfiles/" + filename;
    read_putfile=fopen(file_dire.c_str(),"w");

    // receive the filedata
    while(readBytesLeft>0){
        int read_size = read(newsocket, readBuf, sizeof(readBuf));
        fwrite(readBuf,sizeof(char),read_size,read_putfile);
        readBytesLeft-=read_size;
    }

    /* close file and socket connection with file owner */
    fclose (read_putfile);
    close(newsocket);

    fd_logger->info("DUPLICATION: Finished receiving replica of sdfsfile {}", filename);
    fd_logger->flush();

    // send ack replica to the leader
    tcp_message_header_t tcp_msg_hdr;
    tcp_msg_hdr.header = ack_replica;
    // there need to redesign
    tcp_msg_hdr.filename_size = strlen(filename.c_str());
    tcp_msg_hdr.filedata_size = sizeof(int); 

    /* delay sending ack to leader */
    
    int client_fd;
    if (_form_outgoing_tcp_connection(_leader_no, client_fd)<0){
        perror("outgoing tcp fail\n");
        return -1;
    }

    // send to leader
    send(client_fd,&tcp_msg_hdr,sizeof(tcp_msg_hdr),0);

    // send the filename
    send(client_fd,filename.c_str(), strlen(filename.c_str()),0);

    // send this vm number
    send(client_fd, &_machine_no, sizeof(int), 0);

    close(client_fd);
    
    fd_logger->info("DUPLICATION: Sent 'ack_replica' to leader for sdfsfile {}", filename);
    fd_logger->flush();

    printf("REPLICA: recieved copy of %s\n", filename.c_str());

    return 0;

}

// return the machine no
int SDFSClass::get_machine_no(){
    return _machine_no;
}

/*
    Description: Wakes up client code with condition mutex. Should be called when client function finishes or fails
*/
void SDFSClass::_raise_condition() {

    /* signal main application that the command has finished */
    {
        unique_lock<mutex> lock(command_mutex);
        done_command = 1;
    }
    current_command_condition.notify_one();

}