#include "execution/engine.hpp"
#include "parallel/pool.hpp"
#include "plan/optimizer.hpp"
#include "query.hpp"
TEST(Parallel, Partitions) {
  Demo d;
  S data = "id,g\n";
  for (int i = 0; i < 99; i++)
    data += std::to_string(i) + "," + std::to_string(i < 96 ? 1 : 2) + "\n";
  d.cat.create("big", d.csv(data), 3);
  S sql = "select g,count(*),sum(id),avg(id) from big where id>=2 group by g "
          "order by g";
  auto expected = rows(Database(d.opts()).execute(sql));
  for (unsigned n : {1, 2, 4, 8}) {
    auto o = d.opts();
    o.threads = n;
    Database db(o);
    for (int i = 0; i < 3; i++)
      EXPECT_EQ(rows(db.execute(sql)), expected);
    EXPECT_EQ(rows(db.execute(query(4))),
              rows(Database(d.opts()).execute(query(4))));
    EXPECT_EQ(rows(db.execute(query(2))),
              rows(Database(d.opts()).execute(query(2))));
    EXPECT_EQ(rows(db.execute("select id from big where id>=95")),
              (Rows{{I(95)}, {I(96)}, {I(97)}, {I(98)}}));
    Pool pool(n);
    QueryResult r;
    auto profile = runPlan(optimize(d.plan(sql), o), o, r, &pool);
    EXPECT_EQ(profile.partitions, n);
    EXPECT_EQ(profile.nodes[0].blocks_total, 33u);
    EXPECT_EQ(profile.nodes[1].rows_out, 97u);
  }
}
TEST(Parallel, Exceptions) {
  { Pool idle(2); }
  Pool pool(2);
  auto bad = pool.submit([] { fail("worker error"); });
  auto good = pool.submit([] { return 17; });
  EXPECT_THROW(bad.get(), DbError);
  pool.stop();
  EXPECT_EQ(good.get(), 17);
  EXPECT_THROW(pool.submit([] {}), DbError);
  Demo d;
  auto o = d.opts();
  o.threads = 8;
  Database db(o);
  EXPECT_THROW(db.execute("select id+9223372036854775806 from events"),
               DbError);
  EXPECT_EQ(rows(db.execute("select count(*) from events")), (Rows{{I(8)}}));
}
