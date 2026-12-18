#pragma once
#include "storage/csv.hpp"
#include <fstream>
#include <gtest/gtest.h>
#include <random>
using namespace pdb;
struct Temp {
  fs::path dir = fs::temp_directory_path() /
                 ("pdb test " + std::to_string(std::random_device{}()));
  Temp() {
    if (!fs::create_directory(dir))
      fail("Cannot create temp directory");
  }
  ~Temp() {
    std::error_code e;
    fs::remove_all(dir, e);
  }
  fs::path csv(const S &s) {
    auto p = dir / "input.csv";
    std::ofstream(p, std::ios::binary) << s;
    return p;
  }
};
