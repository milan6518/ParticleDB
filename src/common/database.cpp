#include "particledb/database.hpp"
#include "execution/engine.hpp"
#include "parallel/pool.hpp"
#include "plan/optimizer.hpp"
#include "profile/profile.hpp"
#include "storage/catalog.hpp"
namespace pdb {
S json(const S &s) {
  S out = "\"";
  constexpr char hex[] = "0123456789abcdef";
  for (unsigned char c : s) {
    if (c < 32) {
      out += "\\u00";
      out += hex[c >> 4];
      out += hex[c & 15];
    } else {
      if (c == '"' || c == '\\')
        out += '\\';
      out += char(c);
    }
  }
  return out + "\"";
}
Database::Database(Options o) : options(std::move(o)) {
  options.validate();
  catalog = std::make_unique<Catalog>(options.db);
  if (options.threads > 1)
    pool = std::make_unique<Pool>(options.threads);
}
Database::~Database() = default;
std::vector<S> Database::tables() const {
  std::vector<S> out;
  for (auto &[key, m] : catalog->tables)
    out.push_back(key);
  return out;
}
Schema Database::schema(const S &id) const {
  return catalog->lookup(id).schema;
}
QueryResult Database::execute(const S &sql) try {
  auto start = Clock::now();
  auto st = parse(sql);
  if (auto *c = std::get_if<Create>(&st)) {
    QueryResult r;
    r.created = c->table;
    r.imported =
        catalog
            ->create(c->table, std::u8string(c->path.begin(), c->path.end()),
                     options.block_rows)
            .rows;
    return r;
  }
  auto *explain = std::get_if<Explain>(&st);
  auto *q = explain ? &explain->query : &std::get<Select>(st);
  auto initial = bindQuery(std::move(*q), *catalog);
  auto plan = optimize(initial, options);
  QueryResult result;
  result.schema = plan.output;
  auto profile = describeProfile(plan, options);
  profile.planning_ns = elapsed(start);
  if (!explain || explain->analyze) {
    auto begin = Clock::now();
    auto measured = runPlan(plan, options, result, pool.get());
    profile.execution_ns = elapsed(begin);
    profile.analyzed = true;
    profile.workers = measured.workers;
    profile.partitions = measured.partitions;
    profile.worker_ns = measured.worker_ns;
    profile.serial_reason = measured.serial_reason;
    for (size_t i = 0; i < profile.nodes.size(); i++) {
      auto &m = measured.nodes[i];
      auto &description = profile.nodes[i];
      m.id = i;
      m.name = description.name;
      m.parameters = std::move(description.parameters);
      m.children = std::move(description.children);
      m.columns = std::move(description.columns);
      description = std::move(m);
    }
  }
  if (explain) {
    result = {};
    result.profile = std::make_shared<Profile>(std::move(profile));
  }
  return result;
} catch (const fs::filesystem_error &e) {
  fail(e.what());
}
} // namespace pdb
