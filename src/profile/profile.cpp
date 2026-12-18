#include "profile.hpp"
#include "execution/join.hpp"
#include <sstream>
namespace pdb {
namespace {
S list(const std::vector<S> &strings, bool encode = false) {
  S s;
  for (auto &v : strings) {
    if (!s.empty())
      s += ", ";
    s += encode ? json(v) : v;
  }
  return s;
}
S predicateText(const Predicate &pred) {
  S s = dump(pred.args[0]) + " " + pred.op;
  for (size_t i = 1; i < pred.args.size(); i++)
    s += (i == 1 ? " " : " and ") + dump(pred.args[i]);
  return s;
}
} // namespace
Profile describeProfile(const Plan &p, const Options &o) {
  Profile a;
  a.rules = p.rules;
  a.join = joinMode(p, o);
  if (p.query.join)
    a.serial_reason = "serial join";
  else if (o.threads == 1)
    a.serial_reason = "one thread requested";
  else if (p.sources[0]->blocks.size() < 2)
    a.serial_reason = "fewer than two blocks";
  for (auto &n : p.nodes) {
    Metrics m;
    m.id = a.nodes.size();
    m.name = n.name;
    m.children = n.children;
    std::vector<S> params;
    if (n.name == "Scan") {
      auto &s = p.query.sources[n.source];
      params.push_back(s.name + " AS " + s.alias);
      for (auto [id, slot] : p.slots(n.source))
        m.columns.push_back(p.sources[n.source]->schema[id.index].name);
      m.blocks_total = p.sources[n.source]->blocks.size();
    } else {
      if (n.name == "Filter")
        for (auto &f : n.predicates)
          params.push_back(predicateText(f));
      if (n.name == "Join")
        params.push_back(
            a.join + " " + predicateText(*p.query.join) + " build=" +
            p.query.sources[p.sources[0]->rows < p.sources[1]->rows ? 0 : 1]
                .alias);
      if (n.name == "Aggregate") {
        for (auto &g : p.query.groups)
          params.push_back("group " + dump(g));
        for (auto &e : p.aggregates)
          params.push_back(dump(e));
      }
      if (n.name == "Project")
        for (auto &item : p.query.items)
          params.push_back(dump(item.expr));
      if (n.name == "Sort")
        for (auto &k : p.query.orders)
          params.push_back(p.output[k.slot].name + (k.desc ? " DESC" : " ASC"));
      if (n.name == "Limit")
        params.push_back(std::to_string(*p.query.limit));
      if (n.name == "Project" || n.name == "Sort" || n.name == "Limit") {
        for (auto &f : p.output)
          m.columns.push_back(f.name);
      } else
        for (auto id : n.required)
          m.columns.push_back(p.query.sources[id.source].alias + "." +
                              p.sources[id.source]->schema[id.index].name);
    }
    m.parameters = list(params);
    a.nodes.push_back(std::move(m));
  }
  return a;
}
S Profile::toJson() const {
  std::ostringstream out;
  out << "{\"plan\":{\"analyzed\":" << (analyzed ? "true" : "false")
      << ",\"root\":" << nodes.back().id
      << ",\"inclusive\":true,\"planning_ns\":" << planning_ns
      << ",\"execution_ns\":" << execution_ns << ",\"worker_ns\":" << worker_ns
      << ",\"workers\":" << workers << ",\"partitions\":" << partitions
      << ",\"serial_reason\":" << json(serial_reason)
      << ",\"join\":" << json(join) << ",\"rules\":[" << list(rules, true)
      << "],\"nodes\":[";
  for (auto &m : nodes) {
    if (m.id)
      out << ',';
    out << "{\"id\":" << m.id << ",\"name\":" << json(m.name)
        << ",\"parameters\":" << json(m.parameters) << ",\"columns\":["
        << list(m.columns, true) << "],\"children\":[";
    for (size_t i = 0; i < m.children.size(); i++) {
      if (i)
        out << ',';
      out << m.children[i];
    }
    out << "],\"rows_in\":" << m.rows_in << ",\"rows_out\":" << m.rows_out
        << ",\"batches\":" << m.batches << ",\"time_ns\":" << m.time_ns;
    if (m.name == "Scan")
      out << ",\"blocks_total\":" << m.blocks_total
          << ",\"blocks_skipped\":" << m.blocks_skipped
          << ",\"rows_scanned\":" << m.rows_scanned
          << ",\"bytes_read\":" << m.bytes_read << ",\"columns_read\":["
          << list(m.columns_read, true) << "]";
    out << '}';
  }
  return out.str() + "]}}";
}
S Profile::text() const {
  std::ostringstream out;
  out << (analyzed ? "EXPLAIN ANALYZE" : "EXPLAIN")
      << "  planning_ns=" << planning_ns << " execution_ns=" << execution_ns
      << " worker_ns=" << worker_ns << " partitions=" << partitions
      << " workers=" << workers << " join=" << join << "\n";
  if (!serial_reason.empty())
    out << "Serial path: " << serial_reason << "\n";
  out << "Rules: " << list(rules)
      << "\nOperator times include children within each task. Worker time is "
         "summed.\n";
  for (auto &m : nodes) {
    out << "#" << m.id << " " << m.name << " " << m.parameters << " ["
        << list(m.columns) << "]";
    for (auto id : m.children)
      out << " <- #" << id;
    out << " rows_in=" << m.rows_in << " rows_out=" << m.rows_out
        << " batches=" << m.batches << " time_ns=" << m.time_ns;
    if (m.name == "Scan")
      out << " blocks_total=" << m.blocks_total
          << " blocks_skipped=" << m.blocks_skipped
          << " rows_scanned=" << m.rows_scanned
          << " bytes_read=" << m.bytes_read << " columns_read=["
          << list(m.columns_read) << "]";
    out << "\n";
  }
  return out.str();
}
} // namespace pdb
