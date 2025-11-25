# ECE 428 MP 3

## Summary

A link to MP 3's description can be found [here](https://courses.engr.illinois.edu/cs425/fa2023/MP3.CS425.FA23.pdf). This project is written in C++ using sockets. 

## Prerequisites 

In order to alleviate the responsibility of installing packages onto the user/VMs, we leave anyone who wishes to run the repository the singular responsibility of installing Docker. Depending on your setup, please refer to the following documentation:

- [Docker](https://docs.docker.com/engine/install/)

For setting up this repository onto the VMs assigned for this MP, instructions on installing Docker and running can be found below. 

## Connecting to the VMs

To access VMs remotely, please use "ssh \<netid\>@fa23-cs425-89XX.cs.illinois.edu".

The password would be your school account password (netid password). 

Another option is you could access it directly from the VMWare console by following the steps below:

Connect to campus VPN 
Navigate to https://vc.cs.illinois.edu/ui in a browser
Log in with your NetID and password
Input your VM name in the search bar at the top
Select the VM from the search results and launch the console
You may need to power on the VMs the first time (they might be switched off by default) 

## Setting Up a VM From Scratch with Docker

The following commands install and set up Docker on a VM assigned by the ECE 428 course staff. 

```sh
sudo dnf -y install dnf-plugins-core
sudo dnf config-manager --add-repo https://download.docker.com/linux/centos/docker-ce.repo
sudo yum erase podman buildah
sudo dnf install docker-ce docker-ce-cli containerd.io docker-buildx-plugin docker-compose-plugin
sudo systemctl start docker
```

To check if Docker is running correctly...

```sh
sudo docker run hello-world
```
## Getting Started

Assuming you have properly installed Docker and have built the image, you must start an interactive session with the container before you can start building/running the project. Details for installing Docker can be found above, while details for building the Docker image and running an interactive container can be found below. 

From this point forward, the instructions assume you are within the Docker container. 

From the root directory of your container, navigate to the project and create a build folder. You can accomplish this like so...

```sh
    cd src/
    mkdir build && cd build
```

Next you must run the cmake tool and make all the executable objects from within the build folder. 

```sh
    cmake -DCMAKE_POSITION_INDEPENDENT_CODE=ON .. && make clean && make
```

Note that the -DCMAKE_POSITION_INDEPENDENT_CODE=ON flag is set in order to get around the following [issue](https://github.com/gabime/spdlog/issues/1405) with incorporating SPDLOG as a shared library into the project. 

Afterwards, you may run the tests or examples. To run tests, use the command

```sh
    ctest
```

This will display a summary of which tests have passed/failed. For a more detailed log of the errors, the output will tell you to navigate to '/build/Testing/LastTest.log'. 

For running executables that are not tests but examples that serve as demos for your project, you can simply navigate to '/build/examples' and run any executable files there. For example, from the root directory you may run

```sh
    ./build/example/main
```

Note that to run the host server and client examples that pertain to this MP, they require a JSON configuration file to be created within the project directory. This file *must* be named 'config.json' and *must* be created before running and client/server executables from within the project. An example of how this file must be written resides within the 'example_config.json' file. A detailed explanation follows:

{ \
    "Machine No": 0, \
    "Total Machines": 10, \
    "Machine Config": [ \
        {"No": 1, "HostName": "fa23-cs425-8901.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 2, "HostName": "fa23-cs425-8902.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 3, "HostName": "fa23-cs425-8903.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 4, "HostName": "fa23-cs425-8904.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 5, "HostName": "fa23-cs425-8905.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 6, "HostName": "fa23-cs425-8906.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 7, "HostName": "fa23-cs425-8907.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 8, "HostName": "fa23-cs425-8908.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 9, "HostName": "fa23-cs425-8909.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080}, \
        {"No": 10, "HostName": "fa23-cs425-8910.cs.illinois.edu","IP":"NOT KNOW", "PORT":8080} \
    ] \
}

The json object above is what is contained within the 'example_config.json' file. The 'Machine No' refers to the machine number of the VM and should solely correspond to that VM's machine number i.e. VM 1 would have 'Machine No' equal to 1. 

The 'Total Machines' is the number of VMs to use when running host/client server programs. For example, if this number is 5, then when a client server program is requsting the log files from other VMs, it will only query VMs 1 through 5 (excluding itself). 

The 'Machine Config' portion is an array displaying the host names, IP's, and port numbers to be used for all VM machines. 'IP' will eventually be removed since the VMs do not use static IP addresses, thus the best practice that was implemented was to retrieve the IP address of other VM's via host name. 

## MP 3 Main Application (SDFS)

The main MP executable is the ./main_mp3_example.cpp application in the 'build/example' directory. This application is VM agnostic and requires the 'config.json' file to be created and configured for each VM. This application also takes a number argument specifying the drop rate to be used by that VM which is given as 
```sh
./main_mp3_example.cpp
```

If want to check the TCP bandwidth usage you should run first and type in the current machine no.:
```sh
./tcpdump_example.cpp &
machine_no
```

The easier way:
```sh
tcpdump tcp -nn -q port 8082 | awk '{print $1 ,$NF}' > ../../log_files/tcpdump.log &
```

```sh
kill -3 \<process id\>
```

Then run the main.cpp:
```sh
./main_mp3_example.cpp
```

After you quit the main program, you should kill the tcpdump program by using:
```sh
kill -SIGTSTP [PID or job ID]
```

If you forget the job ID you can type in:
```sh
jobs
```
To check the current running tcpdump job id

The commands used when running the application include:

* list_mem -- prints membership list
* list_self -- prints self entry from membership list
* list_mode -- prints if in Gossip or Gossip + S mode
* join -- must be the first command that is run, joins the group of nodes 
* enable suspicion -- switches to Gossip + S mode
* disable suspicion -- switches to regular Gossip mode
* quit | q -- leave the group

The relevant files for this MP include:

From example folder:
* ./main_mp3_example.cpp
* ./tcpdump_example.cpp

From src/include folders:
* FailureDetectionService.cpp/.hpp
* HelperLibrary.cpp/.hpp


## Running Application in Docker    

On certain machines, the Docker service does not start up automatically (as in the case of the VMs). Thus make sure to start the service at least once during a VM session with the following command:

```sh
sudo systemctl start docker
```

The following command builds a Docker Image from the Docker file in the repo. 

```sh
sudo docker build -t ece428mp3 .
```
The image only ever needs to be built once. After it is built, you can start an interactive container that uses the image with the following command.

```sh
sudo docker run -it --rm --name=ece428testrunmp3 --network host --mount type=bind,source="${PWD}",target=/src ece428mp3
```
Note that for the purpose of running this repository, you must be in an interactive session with a Docker container. Please do not build locally on your machine or the VMs. 

If you leave a container running, you can get its id with the following command and perform commands such as 'sudo docker rm [id]' in order to terminate the container. 

```sh
sudo docker ps -aqf "name=containername"
```