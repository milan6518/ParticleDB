#include "sql/ast.hpp"
#include "support.hpp"
TEST(Parser, Examples) {
  for (int i = 1; i <= 5; i++) {
    std::ifstream f("examples/q" + std::to_string(i) + ".sql");
    S sql((std::istreambuf_iterator<char>(f)), {});
    EXPECT_FALSE(dump(parse(sql)).empty());
  }
  auto st = parse("SeLect 2+3*4, (5-2)*-1e2, 'O''Brien' from t where a between "
                  "1 and 3 AND b=2");
  EXPECT_NE(dump(st).find("(+ 2 (* 3 4))"), S::npos);
  EXPECT_NE(dump(st).find("(* (- 5 2) -100)"), S::npos);
  auto &q = std::get<Select>(st);
  EXPECT_EQ(q.filters.size(), 2u);
  EXPECT_EQ(q.items[2].expr.value, Value("O'Brien"));
  auto tok = lex("a\n  .x")[1];
  EXPECT_EQ(tok.line, 2u);
  EXPECT_EQ(tok.column, 3u);
  EXPECT_EQ(tok.begin, 4u);
}
TEST(Parser, Errors) {
  for (auto sql :
       {"select from", "select a from t where a between 1", "select 'a",
        "select * from t; select * from y", "select count(sum(x)) from t",
        "select a from t or b", "select x from t limit -1"})
    EXPECT_THROW(parse(sql), DbError);
  EXPECT_THROW(parse("select " + S(200, '(') + "x" + S(200, ')') + " from t"),
               DbError);
}
