#include "catalog.hpp"
#include <bit>
#include <cmath>
#include <random>
#include <set>
namespace pdb {
namespace {
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
void check(bool ok) {
  if (!ok)
    fail("Invalid or truncated PDB file");
}
void write(std::ostream &out, const S &s) {
  if (!out.write(s.data(), std::streamsize(s.size())))
    fail("PDB write failed");
}
void put(std::ostream &out, uint64_t x, int n = 8) {
  char buf[8];
  for (int i = 0; i < n; i++, x >>= 8)
    buf[i] = char(x & 255);
  if (!out.write(buf, n))
    fail("PDB write failed");
}
uint64_t get(std::istream &in, int n = 8) {
  unsigned char buf[8];
  check(bool(in.read(reinterpret_cast<char *>(buf), n)));
  uint64_t x = 0;
  while (n)
    x = x * 256 + buf[--n];
  return x;
}
S bytes(std::istream &in, size_t n) {
  S s(n, 0);
  check(bool(in.read(s.data(), std::streamsize(n))));
  return s;
}
uint64_t bits(const Value &v) {
  if (null(v))
    return 0;
  if (type(v) == Type::Int)
    return std::bit_cast<uint64_t>(std::get<I>(v));
  return std::bit_cast<uint64_t>(std::get<double>(v));
}
Value number(Type t, uint64_t x) {
  if (t == Type::Int)
    return std::bit_cast<I>(x);
  double d = std::bit_cast<double>(x);
  check(std::isfinite(d));
  return d;
}
Segment stats(const Column &c, size_t rows) {
  Segment s;
  for (size_t i = 0; i < rows; i++) {
    if (!c.valid.get(i)) {
      ++s.nulls;
      continue;
    }
    if (c.kind == Type::Text)
      continue;
    auto v = c.at(i);
    if (null(s.lo) || v < s.lo)
      s.lo = v;
    if (null(s.hi) || v > s.hi)
      s.hi = v;
  }
  return s;
}
Segment encode(std::ofstream &out, const Column &c, size_t rows) {
  auto s = stats(c, rows);
  s.offset = out.tellp();
  for (size_t i = 0; i < rows; i += 8)
    put(out, c.valid.words[i / 64] >> (i % 64), 1);
  if (c.kind == Type::Text) {
    uint64_t end = 0;
    put(out, 0, 4);
    for (auto &str : c.values<S>()) {
      if (str.size() > UINT32_MAX - end)
        fail("TEXT segment exceeds 4 GiB");
      end += str.size();
      put(out, end, 4);
    }
    for (auto &str : c.values<S>())
      write(out, str);
  } else
    for (size_t i = 0; i < rows; i++)
      put(out, bits(c.at(i)));
  s.bytes = uint64_t(out.tellp()) - s.offset;
  return s;
}
void save(const fs::path &tmp, const fs::path &csv, unsigned capacity,
          const CsvInfo &info) {
  uint64_t k = info.rows / capacity + (info.rows % capacity != 0);
  if (k > UINT32_MAX)
    fail("Too many blocks");
  std::ofstream out(tmp, std::ios::binary);
  write(out, "PDBCOL01");
  put(out, 1, 4);
  put(out, info.schema.size(), 4);
  put(out, info.rows);
  put(out, capacity, 4);
  put(out, k, 4);
  put(out, 0);
  for (auto &f : info.schema) {
    put(out, f.name.size(), 2);
    write(out, f.name);
    put(out, int(f.type), 1);
  }
  std::vector<Block> blocks;
  streamCsv(csv, info, capacity, [&](DataChunk &&b) {
    Block block{uint32_t(b.rows), {}};
    for (auto &c : b.cols)
      block.parts.push_back(encode(out, c, b.rows));
    blocks.push_back(std::move(block));
  });
  auto pos = out.tellp();
  for (auto &b : blocks) {
    put(out, b.rows, 4);
    for (auto &s : b.parts) {
      put(out, s.offset);
      put(out, s.bytes);
      put(out, s.nulls, 4);
      put(out, !null(s.lo), 1);
      put(out, bits(s.lo));
      put(out, bits(s.hi));
    }
  }
  out.seekp(32);
  put(out, uint64_t(pos));
  out.close();
  if (!out)
    fail("PDB close failed");
}
} // namespace
Metadata::Metadata(const fs::path &p) : path(p) {
  std::ifstream in(p, std::ios::binary);
  uint64_t length = fs::file_size(p);
  check(length >= 40 && length <= INT64_MAX);
  check(bytes(in, 8) == "PDBCOL01" && get(in, 4) == 1);
  auto width = get(in, 4);
  rows = get(in);
  capacity = get(in, 4);
  auto count = get(in, 4), dir = get(in);
  check(width && width <= 65535 && capacity && capacity <= 1048576 &&
        dir <= length);
  check(count == rows / capacity + (rows % capacity != 0));
  // width and count bounds guarantee that this multiplication fits in 64 bits.
  check(length - dir == count * (4 + 37 * width));
  std::set<S> names;
  for (size_t i = 0; i < width; i++) {
    auto n = get(in, 2);
    check(n && n <= 128);
    auto field = bytes(in, n);
    auto t = get(in, 1);
    check(identifier(field) && names.insert(lower(field)).second && t >= 1 &&
          t <= 3);
    schema.push_back({field, Type(t)});
  }
  uint64_t pos = in.tellg();
  check(pos <= dir);
  in.seekg(std::streamoff(dir));
  uint64_t remaining = rows;
  for (size_t i = 0; i < count; i++) {
    auto n = get(in, 4);
    check(n == std::min<uint64_t>(remaining, capacity));
    remaining -= n;
    Block block{uint32_t(n), {}};
    for (auto &f : schema) {
      Segment s;
      s.offset = get(in);
      s.bytes = get(in);
      s.nulls = get(in, 4);
      auto known = get(in, 1), lo = get(in), hi = get(in);
      check(s.offset == pos && s.bytes <= dir - pos && s.nulls <= n);
      pos += s.bytes;
      uint64_t base = (n + 7) / 8;
      if (f.type == Type::Text) {
        base += 4 * (n + 1);
        check(s.bytes >= base && s.bytes - base <= UINT32_MAX);
      } else
        check(s.bytes == base + 8 * n);
      check(known == uint64_t(f.type != Type::Text && s.nulls < n));
      if (known) {
        s.lo = number(f.type, lo);
        s.hi = number(f.type, hi);
        check(s.lo <= s.hi);
      } else
        check(!lo && !hi);
      block.parts.push_back(std::move(s));
    }
    blocks.push_back(std::move(block));
  }
  check(pos == dir && !remaining);
}
Column Metadata::read(std::ifstream &in, size_t b, size_t col) const {
  auto n = blocks.at(b).rows;
  auto &s = blocks[b].parts.at(col);
  Type t = schema[col].type;
  Column c(t);
  in.seekg(std::streamoff(s.offset));
  auto mask = bytes(in, (n + 7) / 8);
  if (n % 8)
    check((static_cast<unsigned char>(mask.back()) >> (n % 8)) == 0);
  auto valid = [&](size_t i) { return bool(mask[i / 8] & (1 << (i % 8))); };
  size_t missing = 0;
  for (size_t i = 0; i < n; i++)
    missing += !valid(i);
  check(missing == s.nulls);
  if (t == Type::Text) {
    auto len = s.bytes - mask.size() - 4 * (n + 1);
    std::vector<uint32_t> offsets(n + 1);
    for (auto &x : offsets)
      x = get(in, 4);
    check(!offsets.front() && offsets.back() == len);
    for (size_t i = 0; i < n; i++) {
      auto start = offsets[i], end = offsets[i + 1];
      check(start <= end && end <= len && (valid(i) || start == end));
      S str = bytes(in, end - start);
      check(utf8(str));
      c.add(std::move(str), valid(i));
    }
  } else {
    // Read one segment at a time. Decode byte order explicitly, including on
    // big-endian hosts.
    auto raw = bytes(in, size_t(n) * 8);
    auto decode = [&]<class T>() {
      auto lo = std::get_if<T>(&s.lo), hi = std::get_if<T>(&s.hi);
      auto &dest = std::get<std::vector<T>>(c.data);
      dest.reserve(n);
      for (size_t i = 0; i < n; i++) {
        uint64_t word = 0;
        for (unsigned j = 0; j < 8; j++)
          word |= uint64_t(static_cast<unsigned char>(raw[8 * i + j]))
                  << (8 * j);
        T v = std::bit_cast<T>(word);
        if (valid(i))
          check(lo && hi && v >= *lo && v <= *hi);
        else
          check(!word);
        c.add(v, valid(i));
      }
    };
    if (t == Type::Int)
      decode.template operator()<I>();
    else
      decode.template operator()<double>();
  }
  return c;
}
void Metadata::verify() const {
  std::ifstream in(path, std::ios::binary);
  check(bool(in));
  for (size_t b = 0; b < blocks.size(); b++)
    for (size_t i = 0; i < schema.size(); i++) {
      auto actual = stats(read(in, b, i), blocks[b].rows);
      auto &s = blocks[b].parts[i];
      check(actual.nulls == s.nulls && actual.lo == s.lo && actual.hi == s.hi);
    }
}
Catalog::Catalog(fs::path d) : dir(std::move(d)) {
  fs::create_directories(dir);
  for (auto &e : fs::directory_iterator(dir)) {
    auto p = e.path();
    if (p.extension() != ".pdb" || !e.is_regular_file())
      continue;
    auto id = p.stem().string();
    check(identifier(id) && lower(id) == id);
    tables.try_emplace(id, p);
  }
}
const Metadata &Catalog::lookup(const S &id) const {
  auto it = tables.find(lower(id));
  if (it == tables.end())
    invalid("Unknown table " + id);
  return it->second;
}
const Metadata &Catalog::create(const S &id, const fs::path &csv,
                                unsigned capacity) {
  if (!identifier(id) || !capacity || capacity > 1048576)
    invalid("Invalid table or block size");
  auto key = lower(id);
  auto final = dir / (key + ".pdb");
  if (tables.contains(key) || fs::exists(final))
    invalid("Table already exists: " + id);
  auto info = inspect(csv);
  auto tmp = dir / (key + ".pdb.tmp." + std::to_string(std::random_device{}()));
  if (fs::symlink_status(tmp).type() != fs::file_type::not_found)
    fail("Temporary file already exists");
  try {
    save(tmp, csv, capacity, info);
    Metadata meta(tmp);
    meta.verify();
    meta.path = final;
    fs::rename(tmp, final);
    return tables.emplace(key, std::move(meta)).first->second;
  } catch (...) {
    std::error_code ec;
    fs::remove(tmp, ec);
    throw;
  }
}
} // namespace pdb
