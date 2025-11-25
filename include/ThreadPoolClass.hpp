#pragma once

#include <functional>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>

using namespace std;
using namespace std::placeholders;

class ThreadPool {
public:

    ThreadPool(int lessThanMax = 0);
    ThreadPool(int lessThanMax, sigset_t threadpool_mask);
    ~ThreadPool();

    void Start();
    void QueueJob(const std::function<void()>& job);
    void Stop();
    bool busy();
    int num_threads();
    int max_hardware_threads();

private:
    void _ThreadLoop();

    int _numToCreate;
    bool _hasStopped;
    bool _usingMask; 
    sigset_t _threadpool_mask;

    bool should_terminate = false;           // Tells threads to stop looking for jobs
    std::mutex queue_mutex;                  // Prevents data races to the job queue
    std::condition_variable mutex_condition; // Allows threads to wait on new jobs or termination 
    std::vector<std::thread> threads;
    std::queue<std::function<void()>> jobs;
};