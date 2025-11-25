#include "ClientServer.hpp"

#include <gtest/gtest.h>
#include <fstream>
#include <string>
#include <iostream>
#include <algorithm>

std::string command, test_folder;
std::string result_folder = "../../log_files/total_grep_output.log";

std::ifstream grep_cmd;
ClientServer* c_inst;

bool compareFiles(const std::string& p1, const std::string& p2) {
  std::ifstream f1(p1, std::ifstream::binary|std::ifstream::ate);
  std::ifstream f2(p2, std::ifstream::binary|std::ifstream::ate);

  if (f1.fail() || f2.fail()) {
    return false; //file problem
  }

  if (f1.tellg() != f2.tellg()) {
    return false; //size mismatch
  }

  //seek back to beginning and use std::equal to compare contents
  f1.seekg(0, std::ifstream::beg);
  f2.seekg(0, std::ifstream::beg);
  return std::equal(std::istreambuf_iterator<char>(f1.rdbuf()),
                    std::istreambuf_iterator<char>(),
                    std::istreambuf_iterator<char>(f2.rdbuf()));
}

TEST(LogUnitTestMP1, Fre_Pattern){
    // test the frequent pattern
    for(int i=1;i<=5;i++){
        printf("\nOn line %d\n", i);
        getline(grep_cmd, command);
        // run a grep command 
        c_inst->queryVMs(command, false);

        test_folder = "../../Test_File/testcase" + std::to_string(i) + ".txt";

        bool results = compareFiles(test_folder,result_folder);
        printf("Got result %d\n\n", results);
        EXPECT_TRUE(results);
    }
}

TEST(LogUnitTestMP1, Infre_Pattern){
    // test the infrequent pattern
    for(int i=6;i<=10;i++){
        printf("On line %d\n", i);
        getline(grep_cmd, command);
        // run a grep command 
        c_inst->queryVMs(command, false);

        test_folder = "../../Test_File/testcase" + std::to_string(i) + ".txt";

        bool results = compareFiles(test_folder,result_folder);
        printf("Got result %d\n", results);
        EXPECT_TRUE(results);
    }
}

TEST(LogUnitTestMP1, Regular_Pattern){
    // test the regular expression
    for(int i=11;i<=15;i++){
        printf("On line %d\n", i);
        getline(grep_cmd, command);
        // run a grep command 
        c_inst->queryVMs(command, false);

        test_folder = "../../Test_File/testcase" + std::to_string(i) + ".txt";

        bool results = compareFiles(test_folder,result_folder);
        printf("Got result %d\n", results);
        EXPECT_TRUE(results);
    }
}

TEST(LogUnitTestMP1, Final_Test){

    int flush=4;
    // flush the crash commands
    while(flush>0){
        getline(grep_cmd, command);
        flush--;
    }

    // test the final test
    for(int i=20;i<=29;i++){
        printf("On line %d\n", i);
        getline(grep_cmd, command);
        // run a grep command 
        c_inst->queryVMs(command, false);

        test_folder = "../../Test_File/testcase" + std::to_string(i) + ".txt";

        bool results = compareFiles(test_folder,result_folder);
        printf("Got result %d\n", results);
        EXPECT_TRUE(results);
    }
}

int main (int argc, char **argv) {
    testing::InitGoogleTest(&argc, argv);
    // open grep cmd text
    grep_cmd.open("../../Test_File/grep_cmd.txt");

    // init clientserver
    VMConfigSettings vm_obj = readVMjson();
    c_inst = new ClientServer(vm_obj);

    int result = RUN_ALL_TESTS();

    grep_cmd.close();
    delete c_inst;
    return result;
}

