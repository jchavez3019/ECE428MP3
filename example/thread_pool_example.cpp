#include <iostream>
#include <unistd.h>
#include <stdlib.h>
#include <vector>
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include "ThreadPoolClass.hpp"

#define DEFAULT_THREADS 2

using namespace std;
using namespace std::placeholders;

void thread_fn(int i) {
    printf("This thread is doing the %d'th job\n", i);

    return;
}

struct Foo
{
    void display_greeting()
    {
        std::cout << "Hello, world.\n";
    }
 
    void display_number(int i)
    {
        std::cout << "number: " << i << '\n';
    }
 
    int add_xy(int x, int y)
    {
        return data + x + y;
    }
 
    template<typename... Args> int add_many(Args... args)
    {
        return data + (args + ...);
    }
 
    auto add_them(auto... args) // C++20 required
    {
        return data + (args + ...);
    }
 
    int data = 7;
};

class Person {
    private:
        string name;

    public:
        Person() {
            name = "Jorge";
        }
        void SayName(int i) {
            printf("Name with %s says %d\n", name.c_str(), i);
            return;
        }
};

int main (int argc, char **argv) {

    int num_threads;

    if (argc == 2) {
        num_threads = atoi(argv[1]);
    }
    else {
        num_threads = DEFAULT_THREADS;
    }

    ThreadPool* thread_pool = new ThreadPool(num_threads);

    auto foo_obj = Foo{};

    Person* test_person = new Person();

    thread_pool->Start();

    printf("There are %d threads in the thread pool\n", thread_pool->num_threads());

    /* calls simple function 10 times */
    for (int i = 0; i < 100; i++) {
        auto f2 = bind(thread_fn, i);
        thread_pool->QueueJob(f2);
    }

    /* calls function from a struct */
    auto f3 = bind(mem_fn(&Foo::display_number), foo_obj, 21);
    thread_pool->QueueJob(f3);

    /* calls function from a class */
    auto f4 = bind(mem_fn(&Person::SayName), test_person, 31);
    thread_pool->QueueJob(f4);

    if (thread_pool->busy()) {
        printf("First Check | Thread pool is busy from main\n");
    }
    else {
        printf("First Check | Thread pool is not busy from main\n");
    }

    thread_pool->Stop();

    printf("All threads have stopped\n");

    if (thread_pool->busy()) {
        printf("Second Check | Thread pool is busy from main\n");
    }
    else {
        printf("Second Check | Thread pool is not busy from main\n");
    }

    delete test_person;

    return 0;
}