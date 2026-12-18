#include "plan/optimizer.hpp"
#include "execution/engine.hpp"
#include "query.hpp"
TEST(Optimizer, Folding) {
  Demo d;
  auto p = d.plan("select 2+3*4 from events");
  EXPECT_TRUE(foldConstants(p));
  EXPECT_EQ(p.query.items[0].expr.value, Value(I(14)));
  EXPECT_FALSE(foldConstants(p));
  auto risk = d.plan("select 9223372036854775807+1 from events where id>100");
  EXPECT_FALSE(foldConstants(risk));
}
TEST(Optimizer, Push) {
  Demo d;
  auto initial = d.plan(query(2));
  auto p = optimize(initial, d.opts());
  EXPECT_EQ(initial.query.filters.size(), 1u);
  EXPECT_EQ(p.pushed[0].size(), 1u);
  EXPECT_FALSE(p.slots().contains({0, 0}));
  EXPECT_TRUE(p.slots().contains({0, 1}));
  EXPECT_EQ(describe(p), describe(optimize(p, d.opts())));
  QueryResult r;
  auto profile = runPlan(p, d.opts(), r);
  EXPECT_EQ(profile.nodes[0].columns_read,
            (std::vector<S>{"detector_id", "M", "energy"}));
  auto x = d.plan(
      "select e.id from events as e join detectors as d on e.detector_id=d.id "
      "where d.id>10 and e.id<d.id and e.id+1>2 and e.id>3");
  EXPECT_TRUE(pushPredicates(x));
  EXPECT_EQ(x.query.filters.size(), 3u);
  EXPECT_EQ(x.pushed[1].size(), 1u);
  EXPECT_TRUE(pushProjection(x));
  EXPECT_FALSE(pushProjection(x));
}
TEST(Optimizer, Zones) {
  Demo d;
  auto m = d.cat.lookup("events");
  auto skip = [&](S f, size_t i = 0) {
    auto p = d.plan("select id from events where " + f);
    return impossible(p.query.filters[0], m.blocks[i]);
  };
  for (auto op :
       {"=3", ">2", ">=3", "<1", "<=0", "between 2 and 1", "is null"}) {
    EXPECT_TRUE(skip(S("id ") + op)) << op;
  }
  EXPECT_TRUE(skip("M!=92.1", 2));
  EXPECT_FALSE(skip("M>=90", 3));
  EXPECT_FALSE(skip("id >= 2"));
  EXPECT_FALSE(skip("id <= 1"));
  EXPECT_FALSE(skip("id between 2 and 2"));
  EXPECT_TRUE(skip("id between 3 and 4"));
  EXPECT_FALSE(skip("M is null", 2));
  m.blocks[0].parts[0].nulls = 2;
  EXPECT_TRUE(skip("id is not null"));
  EXPECT_TRUE(skip("id=1"));
  auto txt = d.plan("select name from detectors where name='Z'");
  EXPECT_FALSE(
      impossible(txt.query.filters[0], d.cat.lookup("detectors").blocks[0]));
}
TEST(Optimizer, Q5) {
  Demo d;
  for (int mode : {0, 1, 2}) {
    auto o = d.opts();
    o.optimizer = mode != 0;
    o.pruning = mode == 2;
    auto p =
        optimize(bindQuery(std::get<Explain>(parse(query(5))).query, d.cat), o);
    QueryResult r;
    auto profile = runPlan(p, o, r);
    EXPECT_EQ(rows(r), (Rows{{I(2)}}));
    auto &scan = profile.nodes[0];
    EXPECT_EQ(scan.blocks_total, 4u);
    EXPECT_EQ(scan.blocks_skipped, mode == 2 ? 2u : 0u);
    EXPECT_EQ(scan.rows_scanned, mode == 2 ? 4u : 8u);
    EXPECT_EQ(profile.nodes[1].rows_out, 2u);
    auto count = optimize(d.plan("select count(*) from events"), o);
    QueryResult c;
    EXPECT_EQ(runPlan(count, o, c).nodes[0].bytes_read == 0, o.optimizer);
    Database db(o);
    EXPECT_EQ(rows(db.execute(query(2))),
              rows(Database(d.opts()).execute(query(2))));
    EXPECT_EQ(db.execute("select id from events where id>0 and M>=100").size(),
              2u);
  }
}
