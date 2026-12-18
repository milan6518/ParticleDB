#include "particledb/database.hpp"
#include "particledb/profile.hpp"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <fstream>
#include <iostream>
#include <optional>
#include <set>
using namespace pdb;
S csv(const S &s) {
  if (!s.empty() && s != "\\N" && s.find_first_of(",\r\n\"") == S::npos)
    return s;
  S out = "\"";
  for (char c : s) {
    out += c;
    if (c == '"')
      out += c;
  }
  return out + "\"";
}
void output(const QueryResult &r, const S &format) {
  if (r.profile) {
    if (format == "csv")
      invalid("EXPLAIN supports table or json output");
    std::cout << (format == "json" ? r.profile->toJson() + "\n"
                                   : r.profile->text());
    return;
  }
  if (!r.created.empty()) {
    if (format == "json")
      std::cout << "{\"table\":" << json(r.created)
                << ",\"rows\":" << r.imported << "}\n";
    else if (format == "csv")
      std::cout << "table,rows\n" << r.created << "," << r.imported << "\n";
    else
      std::cout << "Created " << r.created << " (" << r.imported << " rows)\n";
    return;
  }
  bool j = format == "json", c = format == "csv";
  auto sep = (j || c) ? "," : " | ";
  if (j)
    std::cout << "{\"columns\":[";
  for (size_t i = 0; i < r.schema.size(); i++) {
    if (i)
      std::cout << sep;
    auto &f = r.schema[i];
    if (j)
      std::cout << "{\"name\":" << json(f.name)
                << ",\"type\":" << json(name(f.type)) << "}";
    else
      std::cout << (c ? csv(f.name) : f.name);
  }
  std::cout << (j ? "],\"rows\":[" : "\n");
  bool first = true;
  for (auto &b : r.chunks)
    for (size_t i = 0; i < b.size(); i++) {
      if (j)
        std::cout << (first ? "[" : ",[");
      first = false;
      for (size_t k = 0; k < b.cols.size(); k++) {
        if (k)
          std::cout << sep;
        auto v = b.get(k, i);
        S s = display(v);
        if (null(v))
          std::cout << (j ? "null" : c ? "\\N" : "NULL");
        else if (type(v) == Type::Text)
          std::cout << (j ? json(s) : c ? csv(s) : s);
        else
          std::cout << s;
      }
      std::cout << (j ? "]" : "\n");
    }
  if (j)
    std::cout << "]}\n";
}
void execute(Database &db, const S &sql, const S &format) {
  auto i = sql.find_first_not_of(" \t\r\n");
  if (format == "csv" && i != S::npos && lower(sql.substr(i, 7)) == "explain")
    invalid("EXPLAIN supports table or json output");
  output(db.execute(sql), format);
}
void repl(Database &db, const S &format) {
  S line, buf;
  bool quoted = false;
  while (std::getline(std::cin, line)) {
    try {
      if (buf.empty() && line.starts_with(".")) {
        if (line == ".quit")
          return;
        if (line == ".tables") {
          for (auto &t : db.tables())
            std::cout << t << '\n';
        } else if (line.starts_with(".schema ")) {
          for (auto &f : db.schema(line.substr(8)))
            std::cout << f.name << " " << name(f.type) << '\n';
        } else
          invalid("Unknown command");
        continue;
      }
      for (char c : line) {
        if (buf.empty() && (c == ' ' || c == '\t' || c == '\r'))
          continue;
        if (c == '\'')
          quoted = !quoted;
        buf += c;
        if (buf.size() > 1048576)
          invalid("SQL too long");
        if (!quoted && c == ';') {
          auto q = std::move(buf);
          buf.clear();
          try {
            execute(db, q, format);
          } catch (const DbError &e) {
            std::cerr << e.what() << '\n';
          }
        }
      }
      if (!buf.empty())
        buf += '\n';
    } catch (const DbError &e) {
      std::cerr << e.what() << '\n';
      buf.clear();
      quoted = false;
    }
  }
  if (!buf.empty())
    invalid("Incomplete statement");
}
#ifdef _WIN32
int wmain(int argc, wchar_t **wide) try {
  _setmode(_fileno(stdout), _O_BINARY);
  std::vector<S> argv;
  for (int i = 0; i < argc; ++i) {
    auto utf8 = std::filesystem::path(wide[i]).u8string();
    argv.emplace_back(utf8.begin(), utf8.end());
  }
#else
int main(int argc, char **argv) try {
#endif
  Options opt;
  std::string format = "table";
  std::optional<std::string> sql, file;
  std::set<std::string> seen;
  for (int i = 1; i < argc; i++) {
    std::string key = argv[i];
    if (!seen.insert(key).second)
      invalid("Repeated option " + key);
    if (key == "--help") {
      std::cout << "ParticleDB [--db DIR] [--sql TEXT | --file PATH] [--format "
                   "table|csv|json]\n"
                   "[--threads N] [--batch-rows N] [--block-rows N] "
                   "[--no-optimizer] [--no-pruning]\n"
                   "[--join auto|hash|nested] [--help] [--version]\n";
      return 0;
    }
    if (key == "--version") {
      std::cout << "ParticleDB 1.0.0\n";
      return 0;
    }
    if (key == "--no-optimizer") {
      opt.optimizer = false;
      continue;
    }
    if (key == "--no-pruning") {
      opt.pruning = false;
      continue;
    }
    if (++i == argc)
      invalid("Missing argument for " + key);
    std::string v = argv[i];
    if (key == "--db")
      opt.db = std::u8string(v.begin(), v.end());
    else if (key == "--sql")
      sql = v;
    else if (key == "--file")
      file = v;
    else if (key == "--format")
      format = v;
    else if (key == "--threads")
      opt.threads = positive(v, 256);
    else if (key == "--batch-rows")
      opt.batch_rows = positive(v, 1048576);
    else if (key == "--block-rows")
      opt.block_rows = positive(v, 1048576);
    else if (key == "--join")
      opt.join = v;
    else
      invalid("Unknown option " + key);
  }
  opt.validate();
  if (sql && file)
    invalid("Choose --sql or --file");
  if (format != "csv" && format != "json" && format != "table")
    invalid("Invalid output format");
  if (file) {
    std::ifstream f(
        std::filesystem::path(std::u8string(file->begin(), file->end())),
        std::ios::binary);
    if (!f)
      fail("Cannot open SQL file");
    S source(1048577, 0);
    f.read(source.data(), source.size());
    source.resize(f.gcount());
    if (f.bad())
      fail("Cannot read SQL file");
    sql = std::move(source);
  }
  Database db(opt);
  if (sql)
    execute(db, *sql, format);
  else
    repl(db, format);
  return 0;
} catch (const DbError &e) {
  std::cerr << e.what() << '\n';
  return int(e.category);
} catch (const std::filesystem::filesystem_error &e) {
  std::cerr << e.what() << '\n';
  return 3;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
