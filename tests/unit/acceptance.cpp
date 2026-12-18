#include "particledb/profile.hpp"
#include "plan/optimizer.hpp"
#include "query.hpp"

TEST(Acceptance, ZeroLimit) {
  Demo d;
  for (unsigned threads : {1, 4}) {
    auto options = d.opts();
    options.threads = threads;
    Database db(options);
    S sql = "SELECT 9223372036854775807+1 AS x FROM events ORDER BY x LIMIT 0";
    auto result = db.execute(sql);
    EXPECT_EQ(result.size(), 0u);
    EXPECT_EQ(result.schema, (Schema{{"x", Type::Int}}));
    auto plan = db.execute("EXPLAIN ANALYZE " + sql);
    EXPECT_EQ(plan.profile->nodes.front().bytes_read, 0u);
    EXPECT_THROW(db.execute("select missing from events limit 0"), DbError);
  }
}

TEST(Acceptance, LargeNumbersAndSafePushdown) {
  Demo d;
  d.cat.create("bounds",
               d.csv("x\n9007199254740993\n9007199254740992\n-"
                     "9223372036854775808\n9223372036854775807\n"),
               1);
  for (bool optimize : {true, false}) {
    auto o = d.opts();
    o.optimizer = optimize;
    Database db(o);
    EXPECT_EQ(
        db.execute("select x from bounds where x=9007199254740992.0").size(),
        2u);
    EXPECT_EQ(
        db.execute("select x from bounds where x=9007199254740992").size(), 1u);
    EXPECT_EQ(
        db.execute("select x from bounds where x=-9223372036854775808").size(),
        1u);
    EXPECT_EQ(
        db.execute("select x from bounds where x>0 and x<0 and x+1=2").size(),
        0u);
    EXPECT_THROW(db.execute("select x from bounds where x+1=2 and x<0"),
                 DbError);
    EXPECT_EQ(
        rows(db.execute("select floor(null),null+2.0 from bounds limit 1"))
            .at(0)
            .at(1),
        Value{});
  }
}
TEST(Acceptance, AggregationKeysAndAliases) {
  Demo d;
  d.cat.create("pairs",
               d.csv("x,y,z\n\"a,b\",c,-0.0\na,\"b,c\",0.0\n,,0.0\n,,-0.0"), 1);
  auto o = d.opts();
  o.threads = 4;
  Database db(o);
  EXPECT_EQ(db.execute("select x,y,count(*) from pairs group by x,y").size(),
            3u);
  EXPECT_EQ(db.execute("select z,count(*) from pairs group by z").size(), 1u);
  EXPECT_EQ(rows(db.execute(
                "select ID as k from events order by events.id desc limit 1")),
            (Rows{{I(8)}}));
  EXPECT_EQ(
      db.execute(
            "select count(*) as n from events where M between NULL and 105")
          .size(),
      1u);
  EXPECT_EQ(
      rows(db.execute("select count(*) from events where M between 95 and 90")),
      (Rows{{I(0)}}));
  auto plan = optimize(d.plan(query(2)), o);
  EXPECT_TRUE(plan.nodes[1].required.contains({0, 2}));
  EXPECT_FALSE(plan.nodes[1].required.contains({1, 1}));
  EXPECT_FALSE(plan.nodes[3].required.contains({0, 2}));
  EXPECT_TRUE(plan.nodes[3].required.contains({0, 1}));
}
TEST(Acceptance, GroupingAndDuplicateJoin) {
  Demo d;
  d.cat.create("extra",
               d.csv("id,name\n10,Alpha\n20,Beta\n30,Gamma\n20,BetaBackup"), 2);
  auto q = query(2);
  q.replace(q.find("detectors"), 9, "extra");
  Database db(d.opts());
  auto result = db.execute(q);
  EXPECT_EQ(result.size(), 4u);
  EXPECT_EQ(rows(result)[1], (Row{"BetaBackup", I(3), 65.}));
  EXPECT_EQ(
      rows(db.execute("select count(*) from events as e join extra as d on "
                      "d.id=e.detector_id where e.M between 90 and 110")),
      (Rows{{I(8)}}));
}
TEST(Acceptance, ContentVerification) {
  Temp t;
  Catalog c(t.dir);
  auto &m = c.create("txt", t.csv("a\nfoo\nbar\n"), 3);
  auto &part = m.blocks[0].parts[0];
  {
    std::fstream f(m.path, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(part.offset + 5);
    f.put(char(9));
  }
  EXPECT_THROW(m.verify(), DbError);
  auto &numbers = c.create("nums", t.csv("n\n1\n2\n3\n"), 3);
  {
    std::fstream f(numbers.path,
                   std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(fs::file_size(numbers.path) - 8);
    f.put(char(4));
  }
  Metadata reloaded(numbers.path);
  EXPECT_THROW(reloaded.verify(), DbError);
}
TEST(Acceptance, ReuseAndFailures) {
  Temp t;
  auto f = t.csv("a\n1\n2\n3\n");
  auto info = inspect(f);
  t.csv("a\n1\n2\n");
  EXPECT_THROW(streamCsv(f, info, 1, [](DataChunk &&) {}), DbError);
  t.csv("b\n1\n2\n3\n");
  EXPECT_THROW(streamCsv(f, info, 1, [](DataChunk &&) {}), DbError);
  t.csv("a\n1\n2\nno\n");
  EXPECT_THROW(streamCsv(f, info, 1, [](DataChunk &&) {}), DbError);
  Demo d;
  QueryResult out;
  {
    Database db(d.opts());
    out = db.execute(query(2));
    db.execute(query(1));
  }
  EXPECT_EQ(rows(out).front().at(0), Value("Beta"));
}
