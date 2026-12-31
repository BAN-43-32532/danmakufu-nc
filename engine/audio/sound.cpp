module dnc.engine.audio.sound;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.type;
import dnc.engine.core.utility;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;
namespace views = std::views;

namespace engine::runtime {
using utility::PathProperty;

SoundBus::~SoundBus() {
  for (auto handle: live | views::values) {
    auto result = system.destroy_voice(handle);
    if (!result && result.error() != error::invalid_handle && events.failure)
      events.failure(std::string{}, static_cast<int>(result.error()));
  }
}

SoundPlayerState::~SoundPlayerState() {
  if (auto bus = bus_.lock()) {
    {
      std::scoped_lock lock{bus->gate};
      // Auto-delete can recycle the device slot while a script still holds the retired player.
      auto             it = bus->live.find(handle_.index);
      if (it == bus->live.end() || it->second.generation != handle_.generation) return;
      bus->live.erase(it);
    }
    auto result = bus->system.destroy_voice(handle_);
    if (!result && result.error() != error::invalid_handle && bus->events.failure)
      bus->events.failure(path_, static_cast<int>(result.error()));
  }
}

auto SoundPlayerState::snapshot() const -> std::optional<audio::VoiceSnapshot> {
  if (auto bus = bus_.lock())
    if (auto snap = bus->system.voice_snapshot(handle_, false)) return *snap;
  return {};
}

auto SoundPlayerState::sample_rate() const -> std::uint32_t {
  auto bus = bus_.lock();
  return bus ? bus->system.sample_rate(handle_).value_or(0) : 0;
}

auto SoundPlayerState::start_voice_playback(PlayStyle const& style) -> bool {
  auto bus = bus_.lock();
  if (!bus) return false;
  auto& system = bus->system;
  auto& hooks  = bus->events;
  auto  fail   = [&](int code) {
    if (!reported_.exchange(true) && hooks.failure) hooks.failure(path_, code);
    return false;
  };
  auto snap = system.voice_snapshot(handle_, false);
  if (!snap) return fail(-1);
  audio::PlayParams params{
    style.get_start_time(),
    style.is_loop_enable(),
    style.get_loop_start_time(),
    style.get_loop_end_time(),
    style.is_restart(),
    snap->stream.retrigger(source_->size(), isolated_)
  };
  if (!params.retrigger_if_playing) {
    auto             key = PathProperty::get_file_name(path_);
    std::scoped_lock lock{bus->gate};
    if (auto it = bus->info.find(key); it != bus->info.end()) {
      params.loop_start = it->second.time_loop_start;
      params.loop_end   = it->second.time_loop_end;
    }
  }
  if (hooks.order) hooks.order(params.retrigger_if_playing);
  auto before = hooks.trace ? system.output_status().voices_played : 0;
  auto result = system.play(handle_, params);
  if (result) reported_.store(false);
  if (hooks.trace)
    hooks.trace(
      path_,
      {bus->frame.load(),
       system.output_status().voices_played - before,
       snap->playing,
       params.retrigger_if_playing,
       false}
    );
  return result.has_value() || fail(static_cast<int>(result.error()));
}

auto SoundPlayerState::stop_voice_playback() -> bool {
  auto bus = bus_.lock();
  if (!bus) return false;
  auto report = bus->events.lifetime && is_voice_playing();
  auto result = bus->system.stop(handle_);
  if (report && bus->events.trace)
    bus->events.trace(path_, {bus->frame.load(), 0, is_voice_playing(), deleted_.load(), true});
  return result.has_value();
}

auto SoundPlayerState::is_voice_playing() const -> bool {
  auto bus = bus_.lock();
  return bus && bus->system.is_playing(handle_);
}

auto SoundPlayerState::set_sound_division(int index) -> bool {
  auto bus = bus_.lock();
  return bus && index >= 0 && index <= 2 && bus->system.set_division(handle_, static_cast<audio::division>(index));
}

auto SoundPlayerState::set_automatic_deletion(bool enabled) -> bool {
  auto bus = bus_.lock();
  return bus && bus->system.set_auto_delete(handle_, enabled);
}

auto SoundPlayerState::seek_position(double value) -> bool {
  auto bus = bus_.lock();
  return bus && std::isfinite(value) && bus->system.seek(handle_, value);
}

auto SoundPlayerState::set_volume_rate(double value) -> bool {
  auto bus = bus_.lock();
  return bus && std::isfinite(value) && bus->system.set_volume(handle_, value);
}

auto SoundPlayerState::set_pan_rate(double value) -> bool {
  auto bus = bus_.lock();
  return bus && std::isfinite(value) && bus->system.set_pan(handle_, value);
}

auto SoundPlayerState::set_frequency_ratio(float ratio) -> bool {
  auto bus = bus_.lock();
  return bus && bus->system.set_frequency_ratio(handle_, ratio);
}

auto SoundPlayerState::set_fade_state(double value) -> bool {
  auto bus = bus_.lock();
  return bus && std::isfinite(value) && bus->system.set_fade(handle_, value);
}

auto SoundPlayerState::start_fade_delete(double value) -> bool {
  auto bus = bus_.lock();
  return bus && std::isfinite(value) && bus->system.set_fade_delete(handle_, value);
}

auto SoundPlayerState::get_volume_rate() const -> double {
  auto bus = bus_.lock();
  return bus ? bus->system.volume(handle_).value_or(0) : 0;
}

auto SoundPlayerState::get_fade_volume_rate() const -> double {
  auto bus = bus_.lock();
  return bus ? bus->system.fade_rate(handle_).value_or(0) : 0;
}

auto SoundCatalog::cache_stats() const -> StaticCacheStats {
  std::scoped_lock lock{bus_->gate};
  return stats_;
}

auto SoundCatalog::remember(std::string const& path, Cached entry) -> void {
  auto const size = entry.pcm->bytes();
  if (size > limit::max_static_audio_cache_bytes) return;
  while (cache_.size() >= limit::max_static_audio_cache_entries
         || stats_.bytes > limit::max_static_audio_cache_bytes - size) {
    auto oldest   = ranges::min_element(cache_, {}, [](auto const& item) { return item.second.touched; });
    stats_.bytes -= oldest->second.pcm->bytes();
    cache_.erase(oldest);
  }
  cache_.emplace(path, std::move(entry));
  stats_.bytes  += size;
  stats_.entries = cache_.size();
}

auto SoundCatalog::prime(std::string const& path, ByteSource source) -> void {
  if (!source || source.size() >= (1u << 20)) return;
  SoundSource bytes   = std::make_unique<ByteSource>(std::move(source));
  auto        decoder = audio::Decoder::open(ByteSource::shared(bytes));
  if (!decoder || !decoder->resident()) return;
  std::scoped_lock lock{bus_->gate};
  if (!cache_.contains(path)) remember(path, {.pcm = decoder->resident(), .source = bytes, .touched = ++clock_});
}

auto SoundCatalog::pin(std::string const& path, engine::FunctionRef<result<ByteSource>()> open) -> result<SoundSource> {
  {
    std::scoped_lock lock{bus_->gate};
    if (auto it = sources_.find(path); it != sources_.end())
      if (auto bytes = it->second.lock()) return bytes;
  }
  auto input = open();
  if (!input || !*input) return std::unexpected{error::read_failed};
  if (input->size() <= 64) return std::unexpected{error::invalid_stream};
  SoundSource source = std::make_unique<ByteSource>(std::move(*input));
  auto        stream = audio::Decoder::open(ByteSource::shared(source), false);
  if (!stream) return std::unexpected{stream.error()};
  if (!stream->info().supported_by_sx()) return std::unexpected{error::unsupported_format};
  std::scoped_lock lock{bus_->gate};
  auto&            entry = sources_[path];
  if (auto bytes = entry.lock()) return bytes;
  entry = source;
  return source;
}

auto SoundCatalog::first_player(std::string_view path) const -> Player {
  std::scoped_lock lock{bus_->gate};
  auto const       it = players_.find(path);
  if (it == players_.end()) return {};
  for (auto const& player: it->second) {
    if (player->deleted_.load() || !player->sample_rate()) continue;
    if (player.use_count() > 1 || player->is_voice_playing()) return player;
  }
  return {};
}

auto
SoundCatalog::acquire(std::string_view path, bool unique, engine::FunctionRef<result<ByteSource>()> open, bool isolated)
  -> result<Player> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  std::shared_ptr<ByteSource const> source;
  audio::StaticPcm                  pcm;
  std::unique_lock                  lock{bus_->gate};
  auto                              find = [&]() -> Player {
    if (auto it = cache_.find(path); it != cache_.end()) {
      it->second.touched = ++clock_;
      pcm                = it->second.pcm;
      source             = it->second.source;
    }
    if (auto it = players_.find(path); it != players_.end()) {
      auto& row = it->second;
      for (auto pos = row.begin(); pos != row.end(); ++pos) {
        auto const& player = *pos;
        if (player->deleted_.load() || !player->sample_rate()) continue;
        if (!pcm) {
          pcm = bus_->system.resident(player->handle_);
          if (pcm) remember(player->get_path(), {.pcm = pcm, .source = player->source_, .touched = ++clock_});
        }
        if (!unique && !isolated && !player->isolated_) return player;
        if (!source) source = player->source_;
        // A queued reservation or a live script binding owns a separate reference.
        if (
          isolated
          && !unique
          && player->isolated_
          && player.use_count() == 1
          && bus_->system.reset_idle_voice(player->handle_)
        ) {
          player->reported_.store(false);
          ++stats_.reuses;
          // StopSound selects the oldest managed player, including a reused voice.
          ranges::rotate(pos, pos + 1, row.end());
          return row.back();
        }
      }
    }
    if (isolated && !source)
      if (auto it = sources_.find(path); it != sources_.end()) source = it->second.lock();
    return {};
  };
  if (auto player = find()) return player;
  if (!source) {
    lock.unlock();
    auto input = open();
    if (!input || !*input) return std::unexpected(error::read_failed);
    if (input->size() < 44) return std::unexpected(error::invalid_stream);
    lock.lock();
    if (auto player = find()) return player;
    if (!source) source = std::make_unique<ByteSource>(std::move(*input));
  }
  lock.unlock();
  bool const hit    = pcm != nullptr;
  auto       handle = bus_->system.create_voice(ByteSource::shared(source), &pcm, !isolated);
  if (!handle) return std::unexpected(error::invalid_stream);
  Player created = std::make_unique<SoundPlayerState>(bus_, *handle, std::string{path}, source, isolated);
  lock.lock();
  bus_->live.insert_or_assign(handle->index, *handle);
  // Decode without holding the catalog lock. A concurrent classic load may have won.
  if (!unique && !isolated)
    if (auto player = find()) {
      lock.unlock();
      return player;
    }
  if (hit) ++stats_.hits;
  else if (pcm && !cache_.contains(path))
    remember(created->get_path(), {.pcm = std::move(pcm), .source = source, .touched = ++clock_});
  players_[created->get_path()].emplace_back(created);
  return created;
}

auto SoundCatalog::update(bool advance, double dt_sec) -> status {
  ++bus_->frame;
  auto                result = advance ? bus_->system.advance(dt_sec) : status{};
  std::vector<Player> retired;
  std::scoped_lock    lock{bus_->gate};
  bus_->system.read_activity(activity_);
  std::erase_if(sources_, [](auto const& entry) { return entry.second.expired(); });
  for (auto& [path, row]: players_) {
    bool idle_kept{};
    std::erase_if(row, [&](Player const& p) {
      auto h = p->handle_;
      if (!cache_.contains(path)) {
        if (auto pcm = bus_->system.resident(h))
          remember(path, {.pcm = std::move(pcm), .source = p->source_, .touched = ++clock_});
      }
      auto state = h.index < activity_.size() ? activity_[h.index] : audio::VoiceActivity{};
      if (
        !p->deleted_.load()
        && state.generation == h.generation
        && (!state.auto_delete || state.playing || p.use_count() > 1)
      ) {
        if (!p->isolated_ || state.playing || p.use_count() != 1) return false;
        // Keep at most one unbound idle voice per resident effect.
        if (!idle_kept && cache_.contains(path)) {
          idle_kept = true;
          return false;
        }
      }
      retired.emplace_back(p);
      return true;
    });
  }
  std::erase_if(players_, [](auto const& entry) { return entry.second.empty(); });
  return result;
}

auto SoundCatalog::clear() -> bool {
  decltype(players_) old;
  {
    std::scoped_lock lock{bus_->gate};
    old.swap(players_);
    cache_.clear();
    sources_.clear();
    stats_ = {};
  }
  bool ok = true;
  for (auto const& player: old | views::values | views::join)
    if (player->sample_rate() && !player->stop_voice_playback()) ok = false;
  return ok;
}

auto SoundCatalog::fade_all() -> bool {
  std::vector<Player> snapshot;
  {
    std::scoped_lock lock{bus_->gate};
    snapshot.append_range(players_ | views::values | views::join);
  }
  bool ok = true;
  for (auto const& p: snapshot)
    if (p->sample_rate() && !p->start_fade_delete(-20)) ok = false;
  return ok;
}

auto SoundCatalog::volume(audio::division group, double rate) -> status {
  if (!std::isfinite(rate) || group > audio::division::voice) return std::unexpected(error::invalid_argument);
  return bus_->system.set_division_volume(group, rate);
}

auto SoundCatalog::load_info(std::vector<char>& text, engine::FunctionRef<void(SoundInfo const&)> notify)
  -> std::expected<void, SoundInfoError> {
  using utility::Scanner;
  using utility::Token;
  Scanner scanner(text);
  while (scanner.has_next()) {
    Token& tok = scanner.advance_to_next();
    if (tok.type_code() == Token::tk_eof) break;

    if (tok.type_code() == Token::tk_id) {
      auto element = tok.element_at_index();
      if (element == L"SoundInfo") {
        tok = scanner.advance_to_next();
        if (tok.type_code() == Token::tk_newline) tok = scanner.advance_to_next();
        scanner.check_type(tok, Token::tk_openc);

        SoundInfo info;
        while (scanner.has_next()) {
          tok = scanner.advance_to_next();
          if (tok.type_code() == Token::tk_closec) break;
          if (tok.type_code() != Token::tk_id) continue;

          element = tok.element_at_index();
          if (element == L"name") {
            scanner.check_type(scanner.advance_to_next(), Token::tk_equal);
            tok       = scanner.advance_to_next();
            info.name = engine::text::to_utf8(tok.get_string()).value_or(std::string{});
          }
          if (element == L"title") {
            scanner.check_type(scanner.advance_to_next(), Token::tk_equal);
            tok        = scanner.advance_to_next();
            info.title = engine::text::to_utf8(tok.get_string()).value_or(std::string{});
          }
          if (element == L"loop_start_time") {
            scanner.check_type(scanner.advance_to_next(), Token::tk_equal);
            tok                  = scanner.advance_to_next();
            info.time_loop_start = tok.get_real();
          }
          if (element == L"loop_end_time") {
            scanner.check_type(scanner.advance_to_next(), Token::tk_equal);
            tok                = scanner.advance_to_next();
            info.time_loop_end = tok.get_real();
          }
        }

        if (!scanner.has_error() && !info.name.empty()) {
          auto name = PathProperty::get_file_name(info.name);
          {
            std::scoped_lock lock{bus_->gate};
            bus_->info.insert_or_assign(name, info);
          }
          notify(info);
        }
      }
    }
  }

  if (scanner.has_error())
    return std::unexpected(
      SoundInfoError{
        .line    = scanner.line_index_now(),
        .message = engine::text::to_utf8(scanner.error_message_text()).value_or(std::string{})
      }
    );
  return {};
}
}  // namespace engine::runtime
