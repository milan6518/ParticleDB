#include "particledb/options.hpp"
#include <gtest/gtest.h>
TEST(Options, Bounds) {
  EXPECT_EQ(pdb::positive("256", 256), 256u);
  for (auto s : {"0", "-1", "257", "2x", "99999999999999"})
    EXPECT_THROW(pdb::positive(s, 256), pdb::DbError);
}
