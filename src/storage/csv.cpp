#include "csv.hpp"
#include <fstream>
#include <set>
namespace pdb {
namespace {
struct Cell {
  S s;
  bool quoted = false;
  bool missing() const { return !quoted && (s.empty() || s == "\\N"); }
};
struct Reader {
  std::ifstream f;
  size_t record = 0, width = 0;
  explicit Reader(const fs::path &path) : f(path, std::ios::binary) {
    if (!f)
      fail("Cannot open CSV");
    char bom[3];
    f.read(bom, 3);
    if (f.gcount() != 3 || S(bom, 3) != "\xef\xbb\xbf") {
      f.clear();
      f.seekg(0);
    }
  }
  [[noreturn]] void error(size_t c, const S &msg) const {
    fail("CSV record " + std::to_string(record) + ", column " +
         std::to_string(c + 1) + ": " + msg);
  }
  bool next(std::vector<Cell> &row) {
    enum State { Start, Plain, Quoted, Closed };
    State state = Start;
    row.assign(1, Cell{});
    bool started = false;
    ++record;
    for (;;) {
      int ch = f.get();
      auto &cell = row.back();
      if (f.bad())
        error(row.size() - 1, "Read failure");
      if (ch == EOF) {
        if (state == Quoted)
          error(row.size() - 1, "Unclosed quote");
        if (!started)
          return false;
        break;
      }
      if (state == Quoted) {
        if (ch == '"')
          state = Closed;
        else
          cell.s += char(ch);
        continue;
      }
      if (ch == '\r' || ch == '\n') {
        if (ch == '\r' && f.get() != '\n')
          error(row.size() - 1, "Expected LF after CR");
        if (!started && width > 1)
          continue;
        break;
      }
      started = true;
      if (ch == ',') {
        row.emplace_back();
        state = Start;
      } else if (ch == '"') {
        if (state == Plain)
          error(row.size() - 1, "Unexpected quote");
        if (state == Closed)
          cell.s += '"';
        state = Quoted;
        cell.quoted = true;
      } else {
        if (state == Closed)
          error(row.size() - 1, "Unexpected character after quote");
        cell.s += char(ch);
        state = Plain;
      }
    }
    if (width && width != row.size())
      error(std::min(row.size(), width), "Wrong field count");
    for (size_t i = 0; i < row.size(); i++)
      if (!utf8(row[i].s))
        error(i, "Invalid UTF-8");
    return true;
  }
  Schema header() {
    std::vector<Cell> row;
    if (!next(row))
      error(0, "Missing header");
    std::set<S> seen;
    Schema out;
    width = row.size();
    if (width > 65535)
      error(65535, "Too many columns");
    for (auto &c : row) {
      auto n = c.s;
      n.erase(0, n.find_first_not_of(" \t"));
      n.erase(n.find_last_not_of(" \t") + 1);
      if (!identifier(n) || !seen.insert(lower(n)).second)
        error(out.size(), "Invalid or duplicate name " + n);
      out.push_back({n, Type::Null});
    }
    return out;
  }
  Value value(const Cell &c, size_t i) {
    if (c.missing())
      return {};
    try {
      return parseNumber(c.s);
    } catch (const DbError &e) {
      error(i, e.what());
    }
  }
};
} // namespace
CsvInfo inspect(const fs::path &path) {
  Reader r(path);
  CsvInfo info{r.header()};
  std::vector<Cell> row;
  while (r.next(row)) {
    ++info.rows;
    for (size_t i = 0; i < row.size(); i++) {
      auto &t = info.schema[i].type;
      t = std::max(t, type(r.value(row[i], i)));
    }
  }
  for (auto &f : info.schema)
    if (f.type == Type::Null)
      f.type = Type::Text;
  return info;
}
void streamCsv(const fs::path &path, const CsvInfo &info, unsigned block,
               const std::function<void(DataChunk &&)> &emit) {
  Reader r(path);
  auto schema = r.header();
  if (schema.size() != info.schema.size())
    fail("CSV header changed");
  for (size_t i = 0; i < schema.size(); i++)
    if (schema[i].name != info.schema[i].name)
      r.error(i, "Header changed");
  DataChunk b(info.schema);
  uint64_t count = 0;
  std::vector<Cell> row;
  while (r.next(row)) {
    count++;
    for (size_t i = 0; i < row.size(); i++) {
      auto t = info.schema[i].type;
      auto v = r.value(row[i], i);
      if (!null(v)) {
        if (t == Type::Text)
          v = row[i].s;
        else if (t == Type::Double && type(v) == Type::Int)
          v = real(v);
        else if (t != type(v))
          r.error(i, "Type changed");
      }
      b.cols[i].push(v);
    }
    if (++b.rows == block) {
      emit(std::move(b));
      b = DataChunk(info.schema);
    }
  }
  if (count != info.rows)
    fail("CSV row count changed");
  if (b.rows)
    emit(std::move(b));
}
} // namespace pdb
