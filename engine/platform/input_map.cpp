module dnc.engine.platform.input_map;
import std;
import dnc.engine.core.record;

namespace engine::input {
void
KeyReplayManager::update(bool playing, std::function_ref<int(int)> sample, std::function_ref<void(int, int)> apply) {
  if (playing) {
    while (cursor_ < events_.size() && events_[cursor_].frame <= frame_) {
      auto const event = events_[cursor_++];
      if (auto pos = states_.find(event.id); pos != states_.end()) pos->second = event.state;
    }
    for (auto id: targets_) apply(id, states_.at(id));
  } else {
    for (auto id: targets_) {
      int   value = sample(id);
      auto& last  = states_.at(id);
      if (!frame_ || last != value) events_.emplace_back(id, frame_, value);
      last = value;
    }
  }
  if (frame_ < std::numeric_limits<int>::max()) ++frame_;
}

bool KeyReplayManager::valid(record::RecordBuffer const& data) {
  using E = record::RecordEntry;
  if (
    data.get_entry_type("count") != E::TYPE_INTEGER
    || data.get_entry_size("count") != 4
    || data.get_entry_type("data") != E::TYPE_UNKNOWN
  )
    return false;
  auto count = data.get_record_as_integer("count");
  auto bytes = data.get_entry("data")->buffer.bytes();
  if (bytes.size() % sizeof(Event) || !std::cmp_equal(count, bytes.size() / sizeof(Event))) return false;
  int previous{};
  while (!bytes.empty()) {
    Event e{};
    std::memcpy(&e, bytes.data(), sizeof(e));
    if (e.frame < previous || e.state < 0 || e.state > 3) return false;
    previous = e.frame;
    bytes    = bytes.subspan(sizeof(e));
  }
  return true;
}

bool KeyReplayManager::read(record::RecordBuffer const& data) {
  if (!valid(data)) return false;
  events_.resize(static_cast<std::size_t>(data.get_record_as_integer("count")));
  cursor_ = 0;
  frame_  = 0;
  for (auto& value: states_ | std::views::values) value = 0;
  return data.get_record("data", events_.data(), events_.size() * sizeof(Event));
}

bool KeyReplayManager::write(record::RecordBuffer& data) const {
  auto events = std::span(events_).subspan(cursor_);
  return events.size() <= std::numeric_limits<int>::max() / sizeof(Event)
      && data.set_record_as_integer("count", static_cast<int>(events.size()))
      && data.set_record("data", events.data(), events.size_bytes());
}
}  // namespace engine::input
