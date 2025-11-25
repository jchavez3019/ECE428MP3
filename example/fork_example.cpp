#include <iostream>
#include <unistd.h>
#include <stdlib.h>
#include <vector>
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>

using namespace std;

#define NUM_PROCESSES 5

/*
    Description:
        Decodes a processes exit status and returns it.
    Inputs:
        int status -- status returned from terminated process
    Outputs:
        None
    Returns:
        int -- 0 or positive if process exited. Negative if process was killed.
*/
int evaluateStatus(int status) {

    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    else if (WIFSIGNALED(status)) {
        return -WTERMSIG(status);
    }
    else
        return 0;

}

int main (int argc, char **argv) {

    /* holds information of each child */
    vector<pid_t> pids(NUM_PROCESSES,0);
    vector<int> statuses(NUM_PROCESSES, 0);

    pid_t child_pid, wpid;
    int status;

    for (int i = 0; i < NUM_PROCESSES; i++) {

        /* fork a new process */
        child_pid = fork();

        if (child_pid == 0) {
            /* we are the child; just sleep for 3 seconds */
            sleep(3);

            /* perform different actions based on if we are the first generated child, second, third, ... */
            if (i == 0) {
                exit(0);
            }
            else if (i == 1) {
                exit(0);
            }
            else if (i == 2) {
                int ret = 2/0;
                exit(0);
            }
            else if (i == 3) {
                exit(2);
            }
            else if (i == 4) {
                exit(5);
            }

            exit(0);
        }
        else {
            /* we are the parent, store the child's pid and continue */
            pids[i] = child_pid;
        }

    }

    /* wait for every child process to end and store their exit statuses */
    while ((wpid = wait(&status)) > 0) {

        for (int i = 0; i < NUM_PROCESSES; i++) {
            if (pids[i] == wpid) {
                statuses[i] = evaluateStatus(status);
                break;
            }
        }

    }

    /* print the status of every child process */
    for (int i = 0; i < NUM_PROCESSES; i++) {
        if (statuses[i] >= 0) {
            printf("pid: %d sucessfully ended with status %d\n", pids[i], statuses[i]);
        }
        else {
            // printf("pid: %d failed with status %d -> %s\n", pids[i], statuses[i], sys_siglist[-statuses[i]]);
            printf("pid: %d failed with status %d\n", pids[i], statuses[i]);
        }
        
    }


    return 0;
}