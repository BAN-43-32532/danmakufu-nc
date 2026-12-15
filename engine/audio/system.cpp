module;
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

module dnh.engine.audio;

namespace engine::audio {
auto woo_gain(double rate) -> double {
  if (rate <= 0) return 0;
  if (rate >= 1) return 1;
  auto const db = 33.2 * std::log10(rate);
  return std::pow(10.0, db / 20.0);
}

struct AudioSystem::Impl {
  // Kahan summation keeps split ticks aligned with end, loop and fade boundaries.
  struct Clock {
    double seconds{};
    double error{};

    auto tick(double dt) -> void {
      auto const delta = dt - error;
      auto const next  = seconds + delta;
      error            = (next - seconds) - delta;
      seconds          = next;
    }
  };

  struct Slot {
    std::uint32_t          generation{1};
    std::optional<Decoder> decoder;
    VoiceSnapshot          state;
    Clock                  playback, fade;
    double                 initial_volume{};

    auto reset_fade() -> void {
      initial_volume = state.volume;
      fade           = {};
    }

    auto release() -> void {
      decoder.reset();
      ++generation;  // A wrapped generation retires this slot.
    }
  };

  AudioOutputMode       mode;
  std::vector<Slot>     slots;
  std::array<double, 3> divisions{100, 100, 100};

  auto find(VoiceHandle handle) -> Slot* {
    if (handle.index >= slots.size()) return nullptr;
    auto& slot = slots[handle.index];
    return slot.decoder && slot.generation == handle.generation ? &slot : nullptr;
  }
};

AudioSystem::AudioSystem(AudioOutputMode mode): impl_(new Impl{mode, {}}) {}

AudioSystem::AudioSystem(AudioSystem&&) noexcept                    = default;
auto AudioSystem::operator=(AudioSystem&&) noexcept -> AudioSystem& = default;
AudioSystem::~AudioSystem()                                         = default;

auto AudioSystem::output_mode() const -> AudioOutputMode { return impl_->mode; }

auto AudioSystem::create_voice(ByteSource source) -> Result<VoiceHandle> {
  auto decoder = Decoder::open(std::move(source));
  if (!decoder) return std::unexpected(decoder.error());
  auto&       slots = impl_->slots;
  std::size_t index{};
  while (index < slots.size() && (slots[index].decoder || !slots[index].generation)) ++index;
  if (index == slots.size()) slots.emplace_back();
  auto& slot    = slots[index];
  slot.playback = {};
  slot.state    = {.stream = decoder->info()};
  slot.decoder.emplace(std::move(*decoder));
  return VoiceHandle{static_cast<std::uint32_t>(index), slot.generation};
}

auto AudioSystem::destroy_voice(VoiceHandle handle) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  slot->release();
  return {};
}

auto AudioSystem::clear() -> void {
  for (auto& slot: impl_->slots)
    if (slot.decoder) slot.release();
}

auto AudioSystem::play(VoiceHandle handle, PlayParams params) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  auto& state = slot->state;
  if (state.playing && !params.restart) return {};
  auto const duration = state.stream.duration();
  if (params.loop_end == 0) params.loop_end = duration;
  if (!(params.start_time >= 0 && params.start_time < duration) ||
      (params.loop_enable && !(params.loop_start >= 0 && params.loop_start < params.loop_end &&
                               params.loop_end <= duration && params.start_time < params.loop_end)))
    return std::unexpected(Error::invalid_argument);
  slot->playback = {params.start_time};
  state.play     = params;
  state.playing  = true;
  if (state.fade_delete) state.volume = 100;
  state.fade_delete = false;
  state.fade_rate   = 0;
  return {};
}

auto AudioSystem::stop(VoiceHandle handle) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  slot->state.playing = false;
  if (slot->state.auto_delete) slot->release();
  return {};
}

auto AudioSystem::seek(VoiceHandle handle, double seconds) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  auto& state = slot->state;
  if (!(seconds >= 0 && seconds <= state.stream.duration())) return std::unexpected(Error::invalid_argument);
  if (state.playing && state.play.loop_enable && seconds >= state.play.loop_end)
    seconds =
      state.play.loop_start + std::fmod(seconds - state.play.loop_end, state.play.loop_end - state.play.loop_start);
  slot->playback = {seconds};
  if (state.playing && !state.play.loop_enable && seconds == state.stream.duration()) return stop(handle);
  return {};
}

auto AudioSystem::is_playing(VoiceHandle handle) const -> bool {
  auto const* slot = impl_->find(handle);
  return slot && slot->state.playing;
}

auto AudioSystem::set_volume(VoiceHandle handle, double percent) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (!std::isfinite(percent)) return std::unexpected(Error::invalid_argument);
  slot->state.volume = std::clamp(percent, 0.0, 100.0);
  slot->reset_fade();
  return {};
}

auto AudioSystem::set_pan(VoiceHandle handle, double pan) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (!std::isfinite(pan)) return std::unexpected(Error::invalid_argument);
  slot->state.pan = std::clamp(pan, -100.0, 100.0);
  return {};
}

auto AudioSystem::set_division(VoiceHandle handle, Division division) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (std::to_underlying(division) >= impl_->divisions.size()) return std::unexpected(Error::invalid_argument);
  slot->state.division = division;
  return {};
}

auto AudioSystem::set_division_volume(Division division, double percent) -> Status {
  auto const index = std::to_underlying(division);
  if (index >= impl_->divisions.size() || !std::isfinite(percent)) return std::unexpected(Error::invalid_argument);
  impl_->divisions[index] = std::clamp(percent, 0.0, 100.0);
  return {};
}

auto AudioSystem::set_fade(VoiceHandle handle, double rate) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (!std::isfinite(rate)) return std::unexpected(Error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate   = rate;
  slot->state.fade_delete = false;
  return {};
}

auto AudioSystem::set_fade_delete(VoiceHandle handle, double rate) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  if (rate == 0 || !std::isfinite(rate)) return std::unexpected(Error::invalid_argument);
  slot->reset_fade();
  slot->state.fade_rate   = -std::abs(rate);
  slot->state.fade_delete = true;
  return {};
}

auto AudioSystem::set_auto_delete(VoiceHandle handle, bool enabled) -> Status {
  auto* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  slot->state.auto_delete = enabled;
  return {};
}

auto AudioSystem::voice_snapshot(VoiceHandle handle) const -> Result<VoiceSnapshot> {
  auto const* slot = impl_->find(handle);
  if (!slot) return std::unexpected(Error::invalid_handle);
  auto state            = slot->state;
  state.position        = slot->playback.seconds;
  state.division_volume = impl_->divisions[std::to_underlying(state.division)];
  state.gain            = woo_gain(state.volume * state.division_volume / 10000.0);
  return state;
}

auto AudioSystem::volume(VoiceHandle handle) const -> Result<double> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.volume; });
}

auto AudioSystem::fade_rate(VoiceHandle handle) const -> Result<double> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.fade_rate; });
}

auto AudioSystem::sample_rate(VoiceHandle handle) const -> Result<std::uint32_t> {
  return voice_snapshot(handle).transform([](auto const& s) { return s.stream.sample_rate; });
}

// Silent playback advances the timeline without decoding discarded samples.
auto AudioSystem::advance(double dt_sec) -> Status {
  if (!std::isfinite(dt_sec) || dt_sec < 0) return std::unexpected(Error::invalid_argument);
  for (auto& slot: impl_->slots) {
    if (!slot.decoder) continue;
    auto& state = slot.state;
    if (state.fade_rate != 0) {
      slot.fade.tick(dt_sec);
      state.volume = std::clamp(slot.initial_volume + state.fade_rate * slot.fade.seconds, 0.0, 100.0);
      if (state.fade_delete && state.volume == 0) {
        slot.release();
        continue;
      }
    }
    if (!state.playing) continue;
    slot.playback.tick(dt_sec);
    auto&       position = slot.playback.seconds;
    auto const& p        = state.play;
    if (p.loop_enable && position >= p.loop_end) {
      position = p.loop_start + std::fmod(position - p.loop_end, p.loop_end - p.loop_start);
    } else if (!p.loop_enable && position >= state.stream.duration()) {
      position      = state.stream.duration();
      state.playing = false;
      if (state.auto_delete) slot.release();
    }
  }
  return {};
}
}  // namespace engine::audio
