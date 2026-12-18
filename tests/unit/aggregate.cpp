#include "execution/aggregate.hpp"
#include "query.hpp"
TEST(Aggregate, Reference) {
  Demo d;
  Database db(d.opts());
  EXPECT_EQ(
      rows(db.execute(query(1))),
      (Rows{
          {90., I(1)}, {91., I(2)}, {92., I(1)}, {105., I(1)}, {110., I(1)}}));
  EXPECT_EQ(rows(db.execute(query(3))), (Rows{{I(0), {}, {}, {}}}));
  EXPECT_EQ(
      rows(db.execute("select count(*) as n,count(M) as known from events")),
      (Rows{{I(8), I(7)}}));
  EXPECT_EQ(rows(db.execute("select min(name),max(name) from detectors")),
            (Rows{{"Alpha", "Gamma"}}));
  EXPECT_THROW(db.execute("select sum(9223372036854775807) from events"),
               DbError);
}
TEST(Aggregate, Groups) {
  Demo d;
  d.cat.create("g", d.csv("x,y,z\n,,\n,,\n1,a,-2\n1,a,-2\n1,b,3"), 2);
  d.cat.create("emptyx", d.csv("x\n"), 2);
  Database db(d.opts());
  EXPECT_EQ(rows(db.execute("select count(*), x, y, sum(z), count(z) from g "
                            "group by x,y order by x,y")),
            (Rows{{I(2), I(1), "a", I(-4), I(2)},
                  {I(1), I(1), "b", I(3), I(1)},
                  {I(2), {}, {}, {}, I(0)}}));
  EXPECT_EQ(db.execute("select x from emptyx group by x").size(), 0u);
  EXPECT_EQ(rows(db.execute("select count(*),min(x) from emptyx")),
            (Rows{{I(0), {}}}));
}
TEST(Aggregate, Weighted) {
  Demo d;
  auto e = d.plan("select avg(id) from events").aggregates[0];
  AggregateState a, b;
  a.update(e, I(1));
  for (I x : {3, 5, 7})
    b.update(e, x);
  a.merge(e, b);
  EXPECT_EQ(a.finalize(e), Value(4.));
}
