# grabbing devel in order to use nvcc for building CUDA application
# another (maybe better) alternative would be to copy over the object and using only base to run the CUDA object file
FROM ubuntu:20.04

ENV HOME /root

# EXPOSE 5000

SHELL ["/bin/bash", "-c"]

COPY cmake-3.27.4-linux-x86_64.sh /opt/

RUN chmod +x /opt/cmake-3.27.4-linux-x86_64.sh

RUN apt-get update && apt-get -y --no-install-recommends install \
    build-essential \
    clang \
    gpg \
    gdb \
    wget \
    libjsoncpp-dev \
    pkg-config \
    git \
    vim \
    tcpdump

RUN yes | bash /opt/cmake-3.27.4-linux-x86_64.sh
RUN ln -s /cmake-3.27.4-linux-x86_64/bin/* /usr/local/bin
RUN git config --global http.sslverify false

# installs Google's protobufs
# RUN apt-get -y install libprotobuf-dev protobuf-compiler libprotoc-dev
RUN git clone --progress -b v3.10.0 https://github.com/protocolbuffers/protobuf && \
    ( \
      cd protobuf; \
      mkdir build; \
      cd build; \
      cmake ../cmake \
        -DCMAKE_BUILD_TYPE=Release \
        -Dprotobuf_BUILD_SHARED_LIBS=ON \
        -Dprotobuf_BUILD_TESTS=OFF; \
      make -j4 install; \
    ) && \
    rm -rf protobuf

#installs sdplog for generating log files 
# RUN apt -y install libspdlog-dev
# RUN git clone https://github.com/gabime/spdlog.git && \
# cd spdlog && mkdir build && cd build && \
# cmake .. && make -j && cd ../.. && rm -rf spdlog

# for running a web application that runs on local host, this exposes the host outside of the container
# EXPOSE 5000

# change work directory to where the src files are at
# RUN mkdir /build/
# WORKDIR /project/build

# prints NVIDIA details
# CMD nvidia-smi

# build and run the basic cuda application

# runs the pyhton file to test if torch works with the gpu
# CMD python3 ./test_torch.py