#include <string>
#include <string.h>
#include <sys/time.h>
#include <iostream>
#include <signal.h>
#include <stdio.h>

using namespace std;

int checkStop;
FILE* fp;
FILE *output_fp;

void sighandler(int signum){
    printf("Caught signal %d, finish write\n", signum);
    checkStop = 1;
    fclose(fp);
    fclose(output_fp);
}

int main(int argc, char ** argv) {

    signal(SIGTSTP, sighandler);
    string cmd, file_name;
    struct timeval tv;
    struct tm* tm_info;
    char buff[30];


    printf("child process begin writing\n");
    cmd="tcpdump tcp -nn -q port 8082 | awk '{print $1 ,$NF}'";
    file_name = "../../log_files/tcpdump.log" ;

    fp = popen(cmd.c_str(),"r");
    output_fp = fopen(file_name.c_str(), "w+");

    if(fp==nullptr){
        printf("Failed to open cmd file\n");
        return -1;
    }

    if(output_fp==nullptr){
        printf("Failed to open output_fp\n");
        return -1;
    }
    
    char buf[1024];
    int ret;
    printf("begin sending the file\n");
    while(!checkStop) {
        ret = fread(buf, sizeof(char), 1024, fp);
        if(ret == 0)
            continue;
        fwrite(buf, sizeof(char), ret, output_fp);
    }
    
    // catch the sigal and close the fp
    fclose(fp);
    fclose(output_fp);

    printf("write finished\n");

    gettimeofday(&tv, NULL);
    tm_info = localtime(&tv.tv_sec);
    strftime(buff, 26, "%H:%M:%S", tm_info);
    printf("tcpdump program close cur time: %s.%06ld\n", buff, (long) tv.tv_usec);
    return 0;

}
