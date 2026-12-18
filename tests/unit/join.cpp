#include "execution/join.hpp"
#include "query.hpp"
#include <algorithm>
TEST(Join, Example) {
  Demo d;
  for (auto mode : {"auto", "hash", "nested"}) {
    auto o = d.opts();
    o.join = mode;
    o.batch_rows = 2;
    Database db(o);
    EXPECT_EQ(rows(db.execute(query(2))), (Rows{{"Beta", I(3), 65.},
                                                {"Alpha", I(1), 50.},
                                                {"Gamma", I(1), 80.}}));
  }
}
TEST(Join, Multiplicity) {
  Demo d;
  d.cat.create("aa", d.csv("x,y\na,1\na,2\n,3"), 2);
  d.cat.create("bb", d.csv("x,y\na,4\na,5\na,6\n,7"), 2);
  d.cat.create("zz", d.csv("x\n"), 2);
  d.cat.create("zeros", d.csv("x\n-0.0\n0.0"), 2);
  for (auto mode : {"hash", "nested"}) {
    auto o = d.opts();
    o.join = mode;
    o.batch_rows = 2;
    Database db(o);
    for (auto q : {"select * from aa join bb on bb.x=aa.x",
                   "select * from bb join aa on aa.x=bb.x"}) {
      auto result = db.execute(q);
      EXPECT_EQ(result.size(), 6u);
      EXPECT_EQ(result.chunks.size(), 3u);
    }
    EXPECT_EQ(db.execute("select * from aa join zz on aa.x=zz.x").size(), 0u);
    EXPECT_EQ(
        db.execute("select * from aa as a join aa as b on a.x=b.x").size(), 4u);
    EXPECT_EQ(db.execute("select * from zeros as a join zeros as b on a.x=b.x")
                  .size(),
              4u);
  }
}
TEST(Join, FilteredTail) {
  Demo d;
  auto o = d.opts();
  o.batch_rows = 2;
  o.join = "hash";
  Database db(o);
  auto r = db.execute("select e.id from events as e join detectors as d on "
                      "e.detector_id=d.id where e.id<2 and d.id>=10");
  EXPECT_EQ(rows(r), (Rows{{I(1)}}));
}
TEST(Join, Multiset) {
  Demo d;
  std::mt19937 rng(42);
  for (auto table : {"aa", "bb"}) {
    S data = "k,v\n";
    for (int i = 0; i < 80; i++)
      data += std::to_string(rng() % 20) + "," + std::to_string(i) + "\n";
    d.cat.create(table, d.csv(data), 7);
  }
  S sql = "select * from aa join bb on aa.k=bb.k";
  auto o = d.opts();
  EXPECT_EQ(joinMode(d.plan(sql), o), "hash");
  auto result = [&](S mode) {
    o.join = mode;
    auto r = rows(Database(o).execute(sql));
    std::sort(r.begin(), r.end());
    return r;
  };
  EXPECT_EQ(result("hash"), result("nested"));
}
