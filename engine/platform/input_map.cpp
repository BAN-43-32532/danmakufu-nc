module dnc.engine.platform.input_map;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.record;

namespace ranges = std::ranges;
namespace views = std::views;

namespace engine::input {
auto KeyReplayManager::peek(int id) const noexcept -> std::optional<int> {
  auto const it = states_.find(id);
  if (it == states_.end()) return {};
  auto state = it->second;
  for (auto i = cursor_; i < events_.size() && events_[i].frame <= frame_; ++i)
    if (events_[i].id == id) state = events_[i].state;
  return state;
}

auto
KeyReplayManager::update(bool playing, engine::FunctionRef<int(int)> sample, engine::FunctionRef<void(int, int)> apply)
  -> void {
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

auto KeyReplayManager::valid(record::RecordBuffer const& data) -> bool {
  using E = record::RecordEntry;
  if (
    data.get_entry_type("count") != E::type_integer
    || data.get_entry_size("count") != 4
    || data.get_entry_type("data") != E::type_unknown
  )
    return false;
  auto count = data.get_record_as_integer("count");
  auto bytes = data.get_entry("data")->buffer.bytes();
  if (bytes.size() % sizeof(Event) || !std::cmp_equal(count, bytes.size() / sizeof(Event))) return false;
  int previous{};
  while (!bytes.empty()) {
    Event e{};
    static_assert(
      std::is_standard_layout_v<Event> && std::is_trivially_copyable_v<Event> && alignof(Event) == alignof(int)
    );
    ranges::copy(std::as_bytes(bytes.first(sizeof(e))), std::as_writable_bytes(std::span{&e, 1}).begin());
    if (e.frame < previous || e.state < 0 || e.state > 3) return false;
    previous = e.frame;
    bytes    = bytes.subspan(sizeof(e));
  }
  return true;
}

auto KeyReplayManager::read(record::RecordBuffer const& data) -> bool {
  if (!valid(data)) return false;
  events_.resize(static_cast<std::size_t>(data.get_record_as_integer("count")));
  cursor_ = 0;
  frame_  = 0;
  for (auto& value: states_ | views::values) value = 0;
  return data.get_record("data", events_.data(), events_.size() * sizeof(Event));
}

auto KeyReplayManager::write(record::RecordBuffer& data) const -> bool {
  auto events = std::span(events_).subspan(cursor_);
  return events.size() <= std::numeric_limits<int>::max() / sizeof(Event)
      && data.set_record_as_integer("count", static_cast<int>(events.size()))
      && data.set_record("data", events.data(), events.size_bytes());
}
}  // namespace engine::input
