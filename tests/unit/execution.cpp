#include "execution/eval.hpp"
#include "query.hpp"
TEST(Execution, Packets) {
  Demo d;
  for (auto n : {1, 3, 1024}) {
    auto o = d.opts();
    o.batch_rows = n;
    Database db(o);
    EXPECT_EQ(rows(db.execute(query(4))),
              (Rows{{I(8), 110.}, {I(4), 105.}, {I(5), 92.1}}));
    EXPECT_EQ(rows(db.execute("select id from events where id>7")),
              (Rows{{I(8)}}));
    auto zero = db.execute("select * from events limit 0");
    EXPECT_EQ(zero.size(), 0u);
    EXPECT_EQ(zero.schema.size(), 4u);
    EXPECT_EQ(db.execute("select id from events where M=NULL").size(), 0u);
    auto expr =
        rows(db.execute("select floor(-1.2),2+3*4,null*2 from events limit 1"));
    ASSERT_EQ(expr.size(), 1u);
    ASSERT_EQ(expr[0].size(), 3u);
    EXPECT_EQ(expr[0][0], Value(-2.));
    EXPECT_EQ(expr[0][1], Value(I(14)));
    EXPECT_TRUE(null(expr[0][2]));
    for (auto dir : {"asc", "desc"})
      EXPECT_TRUE(
          null(rows(db.execute(S("select M from events order by M ") + dir))
                   .back()[0]));
    EXPECT_EQ(rows(db.execute(
                  "select id from events where M>=90 and id<4 order by id")),
              (Rows{{I(2)}, {I(3)}}));
  }
}
TEST(Execution, Arithmetic) {
  EXPECT_THROW(checked(INT64_MIN, -1, '*'), DbError);
  EXPECT_THROW(checked(INT64_MAX, 1, '+'), DbError);
  EXPECT_THROW(checked(INT64_MIN, 1, '-'), DbError);
  EXPECT_EQ(checked(INT64_MIN, 1, '*'), INT64_MIN);
  EXPECT_EQ(conjunction(Truth::False, Truth::Unknown), Truth::False);
  EXPECT_EQ(conjunction(Truth::True, Truth::Unknown), Truth::Unknown);
  Demo d;
  Database db(d.opts());
  EXPECT_THROW(db.execute("select 1e308*100 from events"), DbError);
  EXPECT_EQ(db.execute("select 1e308*100 from events where id=9").size(), 0u);
}
