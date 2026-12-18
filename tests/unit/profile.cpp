#include "particledb/profile.hpp"
#include "query.hpp"
TEST(Profile, Analyze) {
  Demo d;
  for (auto threads : {1, 8}) {
    auto o = d.opts();
    o.threads = threads;
    Database db(o);
    auto explain =
        db.execute("explain select count(*) from events where M>=100");
    ASSERT_TRUE(explain.profile);
    EXPECT_FALSE(explain.profile->analyzed);
    for (auto &m : explain.profile->nodes) {
      EXPECT_EQ(m.time_ns, 0u);
      EXPECT_EQ(m.bytes_read, 0u);
      EXPECT_EQ(m.rows_out, 0u);
    }
    auto r = db.execute(query(5));
    ASSERT_TRUE(r.profile);
    EXPECT_TRUE(r.profile->analyzed);
    EXPECT_EQ(r.size(), 0u);
    auto &p = *r.profile;
    auto &scan = p.nodes[0];
    EXPECT_EQ(scan.blocks_total, 4u);
    EXPECT_EQ(scan.blocks_skipped, 2u);
    EXPECT_EQ(scan.bytes_read, 34u);
    EXPECT_EQ(scan.rows_scanned, 4u);
    EXPECT_EQ(p.nodes[1].rows_out, 2u);
    EXPECT_EQ(p.nodes.back().rows_out, 1u);
    EXPECT_EQ(p.partitions, threads == 1 ? 1u : 4u);
    EXPECT_GE(p.workers, 1u);
    EXPECT_LE(p.workers, p.partitions);
    auto j = db.execute("explain analyze " + query(2));
    EXPECT_EQ(j.profile->serial_reason, "serial join");
    EXPECT_EQ(j.profile->nodes.back().rows_out, 3u);
  }
}
TEST(Profile, NoRead) {
  Demo d;
  Database db(d.opts());
  auto &m = d.cat.lookup("events");
  fs::resize_file(m.path, 40);
  EXPECT_NO_THROW(db.execute("explain select M from events"));
  EXPECT_THROW(db.execute("explain analyze select M from events"), DbError);
}
