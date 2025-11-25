#include "ThreadPoolClass.hpp"
#include <csignal>

ThreadPool::ThreadPool(int numToCreate /* = 0 */) {
    _numToCreate = numToCreate;
    _hasStopped = false;
    _usingMask = false;
}

ThreadPool::ThreadPool(int numToCreate, sigset_t threadpool_mask) {
    _numToCreate = numToCreate;
    _threadpool_mask = threadpool_mask;
    _hasStopped = false;
    _usingMask = true;
}

ThreadPool::~ThreadPool() {
    if (!_hasStopped)
        Stop();
}

void ThreadPool::Start() {
    uint32_t num_threads;
    if (_numToCreate > 0) {
        num_threads = _numToCreate;
    }
    else {
        num_threads = std::thread::hardware_concurrency() - _numToCreate;
    }

    /* set the mask in the main process so that the thread pool can inherit it */
    if (_usingMask) {
        pthread_sigmask(SIG_BLOCK, &_threadpool_mask, nullptr);
    }
    
    for (uint32_t ii = 0; ii < num_threads; ++ii) {
        threads.emplace_back(std::thread(&ThreadPool::_ThreadLoop,this));
    }

    /* undo the mask from the main process now that the threads have been created */
    if (_usingMask) {
        pthread_sigmask(SIG_UNBLOCK, &_threadpool_mask, nullptr);
    }
}

void ThreadPool::QueueJob(const std::function<void()>& job) {
    
    /* code block so that once out of scope, lock is released */
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        jobs.push(job);
    }

    mutex_condition.notify_one();
}

void ThreadPool::Stop() {

    /* code block so that once out of scope, lock is released */
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        should_terminate = true;
    }

    mutex_condition.notify_all();
    for (std::thread& active_thread : threads) {
        active_thread.join();
    }
    threads.clear();
    _hasStopped = true;
}

bool ThreadPool::busy() {

    bool poolbusy;
    /* code block so that once out of scope, lock is released */
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
        poolbusy = !jobs.empty();
    }
    return poolbusy;
}

int ThreadPool::num_threads() {
    return threads.size();
}

int ThreadPool::max_hardware_threads() {
    return std::thread::hardware_concurrency();
}

void ThreadPool::_ThreadLoop() {
    while (true) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            mutex_condition.wait(lock, [this] {
                return !jobs.empty() || should_terminate;
            });
            if (should_terminate) {
                return;
            }
            job = jobs.front();
            jobs.pop();
        }
        job();
    }
}