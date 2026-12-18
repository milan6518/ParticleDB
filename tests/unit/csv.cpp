#include "support.hpp"
TEST(Csv, Mask) {
  for (size_t n : {0, 1, 63, 64, 65, 1025}) {
    Column a(Type::Int);
    for (size_t i = 0; i < n; i++)
      a.add(I(i), i % 3);
    EXPECT_EQ(a.valid.words.size(), (n + 63) / 64);
    for (size_t i = 0; i < n; i++)
      EXPECT_EQ(a.valid.get(i), bool(i % 3));
  }
}
TEST(Csv, Examples) {
  auto p = "examples/events.csv";
  auto info = inspect(p);
  EXPECT_EQ(info.rows, 8u);
  EXPECT_EQ(info.schema[2].type, Type::Double);
  EXPECT_EQ(info.schema[3].type, Type::Double);
  streamCsv(p, info, 8, [](DataChunk &&b) {
    EXPECT_TRUE(null(b.get(2, 5)));
    EXPECT_TRUE(null(b.get(3, 6)));
    EXPECT_EQ(real(b.get(3, 5)), 90);
  });
}
TEST(Csv, Quotes) {
  Temp t;
  auto p = t.csv("\xef\xbb\xbf x ,y\r\n-1,\"Beograd, "
                 "Srbija\"\r\n\r\n2,\"\"\n,\\N\n3,\"a\"\"b\nc\"\n1.4,\"\\N\"");
  auto info = inspect(p);
  EXPECT_EQ(info.rows, 5u);
  EXPECT_EQ(info.schema[0].type, Type::Double);
  std::vector<Value> out;
  streamCsv(p, info, 2, [&](DataChunk &&b) {
    for (size_t i = 0; i < b.rows; i++)
      out.push_back(b.get(1, i));
  });
  EXPECT_EQ(out,
            (std::vector<Value>{"Beograd, Srbija", "", {}, "a\"b\nc", "\\N"}));
  EXPECT_EQ(inspect(t.csv("a\n\n")).rows, 1u);
  EXPECT_EQ(inspect(t.csv("a\n")).schema[0].type, Type::Text);
}
TEST(Csv, Reject) {
  Temp t;
  for (auto s : {"id,ID", "a,b\n1", "x\n\"abc", "x\n1\n1e400", "x\n\xff",
                 "x\n9223372036854775808", "x,\n1,2", "a\n\"b\"x"})
    EXPECT_THROW(inspect(t.csv(s)), DbError);
}
