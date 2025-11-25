#include "HelperLibrary.hpp"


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

VMConfigSettings_t readVMjson() {
    
    std::ifstream config_file("../../config.json", std::ifstream::binary);
    Json::Value tempConfig;
    config_file >> tempConfig;

    int my_machine_no = tempConfig["Machine No"].asInt();
    int num_machines = tempConfig["Total Machines"].asInt();
    int introducer_no = tempConfig["Introducer No"].asInt();

    vector<string> all_ips;
    vector<string> all_host_names;
    vector<int> all_port_no;
    
    double t_gossip = tempConfig["Tgossip"].asDouble();
    double t_failure = tempConfig["Tfail"].asDouble();
    double t_cleanup = tempConfig["Tcleanup"].asDouble();

    const Json::Value VM_configs = tempConfig["Machine Config"];

    // storage all VMs config follow the range
    for(int i=0;i<VM_configs.size();i++){
        const char* hostName = VM_configs[i]["HostName"].asCString();
        string hostName_s = string(hostName);
        all_host_names.push_back(hostName_s);

        // change hostname to ip address
        struct hostent *host_entry;
        host_entry = gethostbyname(hostName_s.c_str());
        const char* IP = inet_ntoa(*((struct in_addr*) host_entry->h_addr_list[0]));

        string s_IP(IP);

        all_ips.push_back(s_IP);

        int temp_port_no = VM_configs[i]["PORT"].asInt();

        all_port_no.push_back(temp_port_no);

    }

    /* check if a list of directories that are used are given, and if is, pass them along */
    vector<string> usedDirectories;
    if (tempConfig.isMember("UsedDirectories")) {
        const Json::Value listDirectories = tempConfig["UsedDirectories"];
        for (int i = 0; i < listDirectories.size(); i++) {
            const char* directoryName = listDirectories[i].asCString();
            string directoryName_str = directoryName;
            usedDirectories.push_back(directoryName_str);
        }
    }

    return VMConfigSettings(my_machine_no, num_machines, introducer_no, all_host_names, all_ips, all_port_no, t_gossip, t_failure, t_cleanup, usedDirectories);
}

// Merges two subarrays of array[].
// First subarray is arr[begin..mid]
// Second subarray is arr[mid+1..end]
void merge(int* array, int const left, int const mid, int const right)
{
    int const subArrayOne = mid - left + 1;
    int const subArrayTwo = right - mid;
 
    // Create temp arrays
    auto *leftArray = new int[subArrayOne],
         *rightArray = new int[subArrayTwo];
 
    // Copy data to temp arrays leftArray[] and rightArray[]
    for (auto i = 0; i < subArrayOne; i++)
        leftArray[i] = array[left + i];
    for (auto j = 0; j < subArrayTwo; j++)
        rightArray[j] = array[mid + 1 + j];
 
    auto indexOfSubArrayOne = 0, indexOfSubArrayTwo = 0;
    int indexOfMergedArray = left;
 
    // Merge the temp arrays back into array[left..right]
    while (indexOfSubArrayOne < subArrayOne
           && indexOfSubArrayTwo < subArrayTwo) {
        if (leftArray[indexOfSubArrayOne]
            <= rightArray[indexOfSubArrayTwo]) {
            array[indexOfMergedArray]
                = leftArray[indexOfSubArrayOne];
            indexOfSubArrayOne++;
        }
        else {
            array[indexOfMergedArray]
                = rightArray[indexOfSubArrayTwo];
            indexOfSubArrayTwo++;
        }
        indexOfMergedArray++;
    }
 
    // Copy the remaining elements of
    // left[], if there are any
    while (indexOfSubArrayOne < subArrayOne) {
        array[indexOfMergedArray]
            = leftArray[indexOfSubArrayOne];
        indexOfSubArrayOne++;
        indexOfMergedArray++;
    }
 
    // Copy the remaining elements of
    // right[], if there are any
    while (indexOfSubArrayTwo < subArrayTwo) {
        array[indexOfMergedArray]
            = rightArray[indexOfSubArrayTwo];
        indexOfSubArrayTwo++;
        indexOfMergedArray++;
    }
    delete[] leftArray;
    delete[] rightArray;
}
 
// begin is for left index and end is right index
// of the sub-array of arr to be sorted
void mergeSort(int* array, int const begin, int const end)
{
    if (begin >= end)
        return;
 
    int mid = begin + (end - begin) / 2;
    mergeSort(array, begin, mid);
    mergeSort(array, mid + 1, end);
    merge(array, begin, mid, end);
}