#include "sdfs_class.hpp"
#include "HelperLibrary.hpp"

using namespace std;



enum cmd_code {
    bad_entry,
    // usage: put localfilename sdfsfilename
    user_put,
    // usage: get sdfsfilnemae localfilename
    user_get,
    // usage: delete sdfsfilename
    user_delete,
    // usage: ls sdfsfilename
    user_ls,
    // usage: store vm#
    user_store,
    // usage: grep vm#
    // then type in the cmd on anthor line
    local_user_grep,
    user_grep,
    local_user_cat,
    list_mem,
    list_self,
    list_mode,
    join,
    leave,
    //enable_suspicion,
    //disable_suspicion,
    // usage: multiread sdfsfilename vmi ... vmj
    // example: multiread sdfsfile1 1 3 5 6 7 9
    multiread,
    quit
};

cmd_code hashcmd(string const& cmd) {
    if (cmd=="put") return user_put;
    if (cmd=="get") return user_get;
    if (cmd=="delete") return user_delete;
    if (cmd=="ls") return user_ls;
    if (cmd=="store") return user_store;
    if (cmd=="list_mem") return list_mem;
    if (cmd=="list_self") return list_self;
    if (cmd=="list_mode") return list_mode;
    if (cmd=="join") return join;
    if (cmd=="leave") return leave;
    if (cmd=="multiread") return multiread;
    if (cmd=="grep") return local_user_grep;
    if (cmd=="cat") return local_user_cat;
    //if (cmd=="enable suspicion") return enable_suspicion;
    //if (cmd=="disable suspicion") return disable_suspicion;
    //if (cmd=="quit"||cmd=="q") return quit;
    
    return bad_entry;
}

SDFSClass* sdfsclass = nullptr;

/* function declarations */
int checkpid(int p, int machine_no);

int main(int argc, char ** argv){

    VMConfigSettings vm_obj = readVMjson();

    string user_cmd, keyword, local_filename, sdfs_filename, vm_no;

    bool display_tcpdump = true;

    while(1){
        getline(cin, user_cmd);
        //split the user_cmd
        stringstream ss(user_cmd);

        getline(ss, keyword, ' ');
        switch (hashcmd(keyword))
        {
        case user_put:
        {
            getline(ss, local_filename, ' ');
            getline(ss, sdfs_filename);
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            if (!ifstream(local_filename).good()) {
                printf("Please enter a valid filename or make sure the file exists\n");
                break;
            }

            printf("Starting put command for local file %s with sdfs_filename %s\n", local_filename.c_str(), sdfs_filename.c_str());
            // call function deal with put request
            sdfsclass->request_put_command(local_filename, sdfs_filename);
            // user should not do anything after put request
            break;
        }
        case user_get:
        {
            getline(ss, sdfs_filename, ' ');
            getline(ss, local_filename);
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            // call function deal with get request
            sdfsclass->request_get_command(sdfs_filename, local_filename);
            break;
        }
        case multiread:
        {
            getline(ss, sdfs_filename, ' ');
            string vms;
            getline(ss, vms);
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            sdfsclass->request_multiread_command(sdfs_filename, vms);
            break;
        }
        case user_delete:
        {
            getline(ss, sdfs_filename);
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            // call function deal with delete request
            sdfsclass->request_delete_command(sdfs_filename);
            break;
        } 
        case user_ls:
        {
            // call function deal with ls sdfsfilename
            getline(ss, sdfs_filename, ' ');
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            if (sdfsclass->request_ls_command(sdfs_filename) < 0) {
                printf("Unexpected error with ls\n");
            }
            break;
        }
        case user_store:
        {
            // call function deal with store
            getline(ss, vm_no);
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            sdfsclass->request_store_command(stoi(vm_no));
            break;
        }
        case user_grep:
        {
            // call function deal with grep
            getline(ss, vm_no);
            string usr_Grepcmd;
            getline(cin, usr_Grepcmd);
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            sdfsclass->request_grep_command(usr_Grepcmd,stoi(vm_no));
            break;
        }
        case local_user_grep:
        {
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            sdfsclass->request_local_grep_command(user_cmd);
            break;
        }
        case local_user_cat:
        {
            if(sdfsclass==nullptr){
                printf("wrong, please join first\n");
                break;
            }
            sdfsclass->request_local_cat_command(user_cmd);
            break;
        }
        case list_mem:
        {
            if (sdfsclass == nullptr) {
                printf("Cannot list membership list: sdfsclass is null\n");
                break;
            }
            string list_mem_str = sdfsclass->list_mem();
            printf("%s\n", list_mem_str.c_str());
            break;
        }
        case list_self:
        {
            if (sdfsclass == nullptr) {
                printf("Cannot list self: sdfsclass is null\n");
                break;
            }
            string list_self_str = sdfsclass->list_self();
            printf("%s\n", list_self_str.c_str());
            break; 
        }
        case list_mode:
        {
            if (sdfsclass == nullptr) {
                printf("Cannot list self: sdfsclass is null\n");
                break;
            }
            string list_mode_str = sdfsclass->list_mode();
            printf("%s\n", list_mode_str.c_str());
            break; 
        }
        case join:
            /* get vm configurations */
            if (sdfsclass != nullptr) {
                printf("Already joined, cannot rejoin\n");
            }
            
            sdfsclass = new SDFSClass(vm_obj);

            // if(display_tcpdump){     
            //     pid_t p;           
            //     p = fork();
            //     checkpid(p,sdfsclass->get_machine_no());
            // }

            // printf("Begining fault dedection\n");
            // sdfsclass->begin();
            break;
        case leave:
            printf("\n\nEnding fd_inst. Please wait up to 3 seconds for process to end\n");
            delete sdfsclass;
            sdfsclass = nullptr;
            break;
        // case enable_suspicion:
        // {
        //     if (sdfsclass == nullptr) {
        //         printf("Cannot enable suspicion: Fault Detector is null\n");
        //     }
        //     int ret = sdfsclass->enable_suspicion();
        //     if (ret < 0) {
        //         printf("Cannot enable suspicion: Fault Detector is already in suspicion mode\n");
        //     }
        //     else {
        //         printf("Successfully switched to suspicious mode\n");
        //     }

        //     break;
        // }
        // case disable_suspicion:
        // {
        //     if (sdfsclass == nullptr) {
        //         printf("Cannot disable suspicion: Fault Detector is null\n");
        //     }
        //     int ret = sdfsclass->disable_suspicion();
        //     if (ret < 0) {
        //         printf("Cannot disable suspicion: Fault Detector is not in suspicion mode\n");
        //     }
        //     else {
        //         printf("Successfully switched to regular gossip mode\n");
        //     }

        //     break;
        // }
        // case quit:
        //     printf("\n\nEnding fd_inst. Please wait up to 3 seconds for process to end\n");
        //     delete sdfsclass;
        //     return 0;
        case bad_entry:
        default:
            printf("wrong command\n");
            break;
        }

    }

    return 0;

}

// void sighandler(int signum){
//     printf("Caught signal %d, wait 10 seconds\n", signum);
//     sleep(10);
//     exit(1);
// }

int checkpid(int p, int machine_no){
    
    if(p<0){
        perror("wrong!\n");
        return 0;
    } else if(p==0){
                        
        string cmd, file_name;
        struct timeval tv;
        struct tm* tm_info;
        char buff[30];

        // int r = prctl(PR_SET_PDEATHSIG, SIGTERM);
        // if (r == -1) { perror(0); exit(1); }
        // signal(SIGTERM, sighandler);

        // child process keep reading and writing
        printf("child process begin writing\n");
        cmd="tcpdump tcp -nn -q port 8082 | awk '{print $1 ,$NF}'";
        file_name = "../../log_files/tcpdump." + to_string(machine_no) + ".log";

        FILE* fp = popen(cmd.c_str(),"r");
        FILE *output_fp = fopen(file_name.c_str(), "w+");

        if(fp==nullptr){
            printf("Failed to open cmd file\n");
            return -1;
        }

        if(output_fp==nullptr){
            printf("Failed to open output_fp\n");
            return -1;
        }
        
        char buf[1024];
        while(fgets(buf, 1024, fp)) {
            fwrite(buf, sizeof(char), strlen(buf), output_fp);
        }
        
        // never reach here, because there is always file in fp
        fclose(fp);

        fclose(output_fp);

        gettimeofday(&tv, NULL);
        tm_info = localtime(&tv.tv_sec);
        strftime(buff, 26, "%H:%M:%S", tm_info);
        printf("child process close cur time: %s.%06ld\n", buff, (long) tv.tv_usec);
        return 0;
    }
}