module dnc.engine.stg.controller;
import std;
import dnc.engine.script.vm;

namespace engine::stg {
auto requested_areas(script::ScriptValue const& result) -> std::set<std::string> {
  std::set<std::string> areas;
  if (!result.has_data() || !result.get_type() || result.get_type()->get_kind() != script::TypeData::tk_array)
    return areas;
  auto count = result.length_as_array();
  for (unsigned i = 0; i < count; ++i) areas.emplace(script::common_key(result.index_as_array(i).as_string()));
  return areas;
}
}  // namespace engine::stg
