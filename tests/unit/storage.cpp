#include "storage/catalog.hpp"
#include "support.hpp"
TEST(Storage, Reopen) {
  Temp t;
  {
    Catalog cat(t.dir);
    auto &m =
        cat.create("DataX", t.csv("a,b,c\n1,2.5,čć\n-2,,\"\"\n,3e2,東京"), 2);
    EXPECT_EQ(m.blocks.back().rows, 1u);
    EXPECT_THROW(cat.create("DataX", "broken", 2), DbError);
    EXPECT_THROW(cat.create("../file", "broken", 2), DbError);
    EXPECT_THROW(cat.create("bad", t.csv("x\n\""), 2), DbError);
  }
  Catalog cat(t.dir);
  auto &m = cat.lookup("dataX");
  m.verify();
  std::ifstream in(m.path, std::ios::binary);
  EXPECT_EQ(m.read(in, 1, 2).at(0), Value("東京"));
  EXPECT_EQ(m.read(in, 0, 2).at(1), Value(""));
  EXPECT_EQ(m.read(in, 0, 0).at(1), Value(I(-2)));
  EXPECT_TRUE(null(m.read(in, 0, 1).at(1)));
  EXPECT_EQ(cat.tables.size(), 1u);
}
TEST(Storage, Corruption) {
  Temp t;
  Catalog c(t.dir);
  auto &m = c.create("events", "examples/events.csv", 2);
  auto p = t.dir / "copy";
  for (uint64_t pos :
       {uint64_t(0), uint64_t(8), uint64_t(32), fs::file_size(m.path) - 37,
        m.blocks.front().parts[0].offset}) {
    fs::copy_file(m.path, p, fs::copy_options::overwrite_existing);
    {
      std::fstream out(p, std::ios::binary | std::ios::in | std::ios::out);
      out.seekp(pos);
      out.put(char(255));
    }
    EXPECT_THROW(Metadata(p).verify(), DbError);
  }
  fs::resize_file(p, fs::file_size(p) - 3);
  EXPECT_THROW(Metadata(p).verify(), DbError);
}
