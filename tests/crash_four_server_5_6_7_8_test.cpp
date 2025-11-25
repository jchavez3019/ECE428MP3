#include "ClientServer.hpp"

#include <gtest/gtest.h>
#include <fstream>
#include <string>
#include <iostream>
#include <algorithm>

std::string command, test_folder;
std::string result_folder = "../../log_files/total_grep_output.log";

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

TEST(LogUnitTestMP1, Crash_FifthToEighth_Server){

    command = ("grep -c Mozilla");
    // run a grep command 
    c_inst->queryVMs(command);

    test_folder = "../../Test_File/testcase" + std::to_string(19) + ".txt";

    bool results = compareFiles(test_folder,result_folder);

    EXPECT_TRUE(results);

}

int main (int argc, char **argv) {
    testing::InitGoogleTest(&argc, argv);
    // open grep cmd text

    // init clientserver
    VMConfigSettings vm_obj = readVMjson();
    c_inst = new ClientServer(vm_obj);

    int result = RUN_ALL_TESTS();

    delete c_inst;
    return result;
}
