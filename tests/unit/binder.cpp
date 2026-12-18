#include "query.hpp"
TEST(Binder, Plan) {
  Demo d;
  auto p = d.plan(query(2));
  std::cout << describe(p);
  EXPECT_EQ(p.nodes.size(), 7u);
  EXPECT_EQ(p.nodes[2].name, "Join");
  EXPECT_EQ(p.nodes[5].name, "Project");
  EXPECT_EQ(p.output[1], (Field{"n", Type::Int}));
  EXPECT_EQ(p.query.orders[0].slot, 1u);
  EXPECT_TRUE(p.needed.contains({0, 1}));
  EXPECT_FALSE(p.needed.contains({0, 0}));
  auto self = d.plan("select * from events as a join events as b on a.id=b.id");
  EXPECT_EQ(self.output[4].name, "b.id");
  EXPECT_EQ(self.slots().at({1, 0}), 4u);
}
TEST(Binder, RejectedBeforeRead) {
  Demo d;
  for (auto s :
       {"select missing from events", "select events.id from events as e",
        "select id from events join detectors on events.id=detectors.id",
        "select sum(name) from detectors",
        "select * from events as e join detectors as d on e.M=d.id",
        "select id,count(*) from events", "select id as x,M as X from events",
        "select id from events order by M", "select M+1 from events group by M",
        "select * from events as x join events as x on x.id=x.id"})
    EXPECT_THROW(d.plan(s), DbError);
}
