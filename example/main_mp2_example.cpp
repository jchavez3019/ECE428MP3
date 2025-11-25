#include "FailureDetectionService.hpp"
#include "HelperLibrary.hpp"

using namespace std;

enum cmd_code {
    bad_entry,
    list_mem,
    list_self,
    list_mode,
    join,
    leave,
    enable_suspicion,
    disable_suspicion,
    quit,
};

cmd_code hashcmd(string const& cmd) {
    if (cmd=="list_mem") return list_mem;
    if (cmd=="list_self") return list_self;
    if (cmd=="list_mode") return list_mode;
    if (cmd=="join") return join;
    if (cmd=="leave") return leave;
    if (cmd=="enable suspicion") return enable_suspicion;
    if (cmd=="disable suspicion") return disable_suspicion;
    if (cmd=="quit"||cmd=="q") return quit;

    return bad_entry;
};

// void tstp_handler(int sig_num) {
//     printf("Node marked failed by another member, crashing application\n");
//     signal(SIGTSTP, SIG_DFL);
//     raise(SIGTSTP);
//     exit(sig_num);
// }

FailureDetector* fd_inst;

int main(int argc, char ** argv){

    /* registering signal handler to print before crashing the application */
    // signal(SIGTSTP, tstp_handler);

    int drop_rate = 0;

    if (argc == 2) {
        string drop_rate_str = argv[1];
        drop_rate = atoi(drop_rate_str.c_str());
    }

    printf("Using a drop rate of %d\n", drop_rate);

    VMConfigSettings vm_obj = readVMjson();

    printf("Please input \"join\" to join into the group\n");
    
    /* wait for user command */
    string user_cmd;
    while(1){
        getline(cin, user_cmd);
        switch (hashcmd(user_cmd))
        {
        case list_mem:
        {
            if (fd_inst == nullptr) {
                printf("Cannot list membership list: Fault Detector is null\n");
                break;
            }
            string list_mem_str = fd_inst->list_mem();
            printf("%s\n", list_mem_str.c_str());
            break;
        }
        case list_self:
        {
            if (fd_inst == nullptr) {
                printf("Cannot list self: Fault Detector is null\n");
                break;
            }
            string list_self_str = fd_inst->list_self();
            printf("%s\n", list_self_str.c_str());
            break; 
        }
        case list_mode:
        {
            if (fd_inst == nullptr) {
                printf("Cannot list self: Fault Detector is null\n");
                break;
            }
            string list_mode_str = fd_inst->list_mode();
            printf("%s\n", list_mode_str.c_str());
            break; 
        }
        case join:
            /* get vm configurations */
            if (fd_inst != nullptr) {
                printf("Already joined, cannot rejoin\n");
            }
            fd_inst = new FailureDetector(vm_obj, drop_rate);

            printf("Begining fault dedection\n");
            fd_inst->begin();
            break;
        case leave:
            printf("\n\nEnding fd_inst. Please wait up to 3 seconds for process to end\n");
            delete fd_inst;
            fd_inst = nullptr;
            break;
        case enable_suspicion:
        {
            if (fd_inst == nullptr) {
                printf("Cannot enable suspicion: Fault Detector is null\n");
            }
            int ret = fd_inst->enable_suspicion();
            if (ret < 0) {
                printf("Cannot enable suspicion: Fault Detector is already in suspicion mode\n");
            }
            else {
                printf("Successfully switched to suspicious mode\n");
            }

            break;
        }
        case disable_suspicion:
        {
            if (fd_inst == nullptr) {
                printf("Cannot disable suspicion: Fault Detector is null\n");
            }
            int ret = fd_inst->disable_suspicion();
            if (ret < 0) {
                printf("Cannot disable suspicion: Fault Detector is not in suspicion mode\n");
            }
            else {
                printf("Successfully switched to regular gossip mode\n");
            }

            break;
        }        
        case quit:
            printf("\n\nEnding fd_inst. Please wait up to 3 seconds for process to end\n");
            delete fd_inst;
            return 0;
        case bad_entry:
            printf("Wrong command\n");
        default:
            printf("wrong command\n");
            break;
        }

    }

    return 0;

}