#include <version>
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
// The Windows SDK packs XAPO records at one byte. WinLibs omits that
// pragma, but XAudio2 passes 12-byte lock records on x64.
#include <cstddef>
#include <cstdint>
#include <poppack.h>
#include <pshpack1.h>
#include <xapo.h>

import std;
import dnc.engine.platform;
import dnc.engine.audio.sound;
import dnc.engine.audio.spectrum;
import dnc.engine.session.entity;
import dnc.test.fixture;
import dnc.engine.core;
import dnc.engine.core.vfs;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;

extern "C" auto dnc_create_peak_limiter() noexcept -> IXAPO*;

namespace {
// Reference rules for the original frame and playback contracts.
constexpr auto keep_player(bool valid, bool auto_delete, bool playing) noexcept -> bool {
  return valid && (!auto_delete || playing);
}

constexpr auto apply_sound_info(auto& params, double start, double end) noexcept -> void {
  if (params.retrigger_if_playing) return;
  params.loop_start = start;
  params.loop_end   = end;
}

using namespace engine;
using namespace engine::audio;
using byte_buffer = std::vector<std::byte>;

auto check(bool condition, std::source_location loc = std::source_location::current()) -> void {
  if (!condition) {
    std::print(std::cerr, "Failed at audio.cpp:{:d}\n", loc.line());
    std::terminate();
  }
}

auto tone(std::string_view name) -> byte_buffer {
  auto const  path = fs::path(__FILE__).parent_path() / name;
  byte_buffer bytes(fs::file_size(path));
  check(test_files::read_at(path, 0, bytes));
  return bytes;
}

auto wave(unsigned format, unsigned bits, byte_buffer const& data, unsigned rate = 8000) -> byte_buffer {
  byte_buffer bytes;
  auto const  put = [&](unsigned v, unsigned n = 4) {
    for (unsigned i = 0; i < n; ++i) bytes.push_back(static_cast<std::byte>(v >> (i * 8)));
  };
  auto const width    = bits / 8;
  auto const count    = static_cast<unsigned>(data.size());
  bool const extended = format == 0xfffe;
  put(0x46464952);
  put((extended ? 60U : 36U) + count + count % 2);
  put(0x45564157);
  put(0x20746d66);
  put(extended ? 40 : 16);
  put(format, 2);
  put(1, 2);
  put(rate);
  put(rate * width);
  put(width, 2);
  put(bits, 2);
  if (extended) {
    put(22, 2);
    put(bits, 2);
    put(4);
    put(3);
    put(0x00100000);
    put(0xaa000080);
    put(0x719b3800);
  }
  put(0x61746164);
  put(count);
  bytes.insert(bytes.end(), data.begin(), data.end());
  if (count % 2) put(0, 1);
  return bytes;
}

// Direct DFT oracle, independent of the runtime FFT and its convolution padding.
auto spectrum_cases() -> void {
  struct Length {
    unsigned requested, transformed;
  };

  for (auto [frames, length]: std::to_array<Length>({
         {32, 32},
         {47, 32},
         {48, 32},
         {49, 49},
         {53, 53},
         {64, 64},
         {97, 97}
  }))
    for (auto channels: {1u, 2u}) {
      std::vector<float> input(frames * channels);
      for (unsigned i{}; i < frames; ++i) {
        input[i * channels] = static_cast<float>(static_cast<int>(i * 19 % 31) - 15) / 16.F;
        if (channels == 2) input[i * channels + 1] = .25F;
      }
      for (bool label: {false, true})
        for (auto available: {frames, frames / 3}) {
          auto const          used = ranges::min({length, available, label ? frames : frames / channels});
          std::vector<double> reference;
          for (unsigned k{1}; k < length / 2; ++k) {
            std::complex<double> bin{};
            for (unsigned j{}; j < used; ++j) {
              double const x      = 2. * std::numbers::pi * j;
              auto const   window = .54 * (1. - std::cos(x / (length - 1)));
              bin                += window * input[j * channels] * std::polar(1., x * k / length);
            }
            reference.push_back(std::log(1. + std::norm(bin)));
            if (k == length / 2 - 1) reference.push_back(bin.real());
          }
          for (bool logarithmic: {false, true}) {
            std::vector<double> actual(139);
            Spectrum const      settings{
              .frames = frames, .channels = channels, .bits = 16, .zlabel = label, .logarithmic = logarithmic
            };
            settings.analyze(std::span{input}.first(available * channels), actual);
            for (unsigned i{}; i < actual.size(); ++i) {
              auto const p = static_cast<double>(i) / static_cast<double>(actual.size());
              auto const t = (logarithmic ? (std::pow(10., 1.69460519893 * p) - 1.) / 49.5 : p) * (length / 2 - 1);
              auto const a = static_cast<unsigned>(t);
              auto const f = t - a;
              auto const expected = std::lerp(reference[a], reference[a + 1], f * f * (3 - 2 * f));
              check(std::abs(actual[i] - expected) < 1e-9);
            }
          }
        }
    }
}

auto decode(byte_buffer const& bytes, codec codec) -> void {
  auto d = Decoder::open(ByteSource::memory(bytes));
  check(d && d->info().codec == codec);
  auto const info = d->info();
  auto const rate = info.sample_rate, channels = info.channels;
  auto const frames = info.frames;
  auto const bits = info.bits_per_sample, align = info.block_align;
  check(bits > 0 && (codec != codec::wav || align == channels * ((bits + 7) / 8)));
  check(frames > 500 && (codec == codec::wav ? rate == 8000 && channels == 1 : rate == 44100 && channels == 2));
  std::vector<float> reference(frames * channels), block(127 * channels);
  for (std::size_t n = 0; n < frames;) {
    auto const count = d->read(block);
    check(count && *count == ranges::min(127uz, static_cast<std::size_t>(frames - n)));
    ranges::copy_n(block.begin(), *count * channels, reference.begin() + n * channels);
    n += *count;
  }
  check(d->read(block) == 0 && d->tell() == frames && !d->seek(frames + 1));
  check(ranges::any_of(reference, [](float x) { return std::abs(x) > 0.05F; }));
  for (auto start: {frames / 2, frames - 127, frames / 4, std::uint64_t{0}}) {
    check(d->seek(start) && d->tell() == start && d->read(block) == 127);
    for (std::size_t i = 0; i < block.size(); ++i) check(std::abs(block[i] - reference[start * channels + i]) < 1e-5F);
  }
  check(!d->read(block, {250, 250}) && !d->read(block, {0, frames + 1}));
  auto const loop = frames - 160;
  check(d->seek(loop + 42) && d->read(block, {loop, loop + 50}) == 127);
  for (std::size_t i = 0; i < block.size(); ++i)
    check(std::abs(block[i] - reference[loop * channels + (42 * channels + i) % (50 * channels)]) < 1e-5F);
}

auto short_reads(byte_buffer const& bytes) -> void {
  auto source = ByteSource::owned(bytes);
  source.set_read_limit(3);
  auto d = Decoder::open(std::move(source));
  check(d && !source.size() && !source.seek(0));
  std::vector<float> block(7 * d->info().channels);
  for (unsigned i = 0; i < 100; ++i) check(d->seek(i) && d->read(block) == 7);

  auto const path =
    fs::current_path()
    / ("dnc_audio_slice_" + std::to_string(chrono::steady_clock::now().time_since_epoch().count()) + ".bin");
  {
    test_files::Writer out(path);
    out.append("skip");
    out.append(bytes);
    out.append("tail");
  }
  check(!ByteSource::file(path.c_str(), {5, bytes.size() + 4}).size());
  auto file = ByteSource::file(path.c_str(), {4, bytes.size()});
  file.set_read_limit(3);
  check(file.seek(bytes.size() - 2));
  std::vector<std::byte> last(4);
  check(file.read(last) == 2 && last[1] == bytes.back() && file.read(last) == 0 && file.seek(0));
  auto cached = Decoder::open(std::move(file));
  check(cached && fs::remove(path));
  check(cached->read(block) == 7);
}

auto clock_test(byte_buffer const& bytes) -> void {
  EngineContext context;
  auto&         a      = context.audio;
  auto          create = [&] {
    auto v = a.create_voice(ByteSource::memory(bytes));
    check(v.has_value());
    return *v;
  };
  check(a.output_mode() == audio_output_mode::silent_virtual_clock);
  auto const h = create();
  check(!a.is_playing(h) && a.sample_rate(h) == 8000 && a.volume(h) == 100);
  check(a.play(h, {.start_time = 0.125}) && a.advance(0.125) && a.is_playing(h));
  std::vector<VoiceActivity> activity;
  a.read_activity(activity);
  check(
    activity.at(h.index).generation == h.generation && activity.at(h.index).playing && !activity.at(h.index).auto_delete
  );
  check(a.play(h) && a.voice_snapshot(h)->position == 0.25);
  check(a.output_status().voices_created == 1 && a.output_status().voices_played == 1);
  for (unsigned i = 0; i < 16; ++i) {
    check(a.play(h, {.start_time = 0.125, .retrigger_if_playing = true}) && a.voice_snapshot(h)->position == 0.125);
    check(a.output_status().voices_played == 2 + i && a.advance(0.125));
  }
  check(
    a.play(h, {.start_time = 0.5}) && a.voice_snapshot(h)->position == 0.25 && a.output_status().voices_played == 17
  );
  check(a.stop(h) && a.play(h, {.resume_from_pause = true}) && a.voice_snapshot(h)->position == 0.25);
  check(
    a.stop(h) && a.play(h, {.start_time = 0.125, .resume_from_pause = false}) && a.voice_snapshot(h)->position == 0.125
  );
  check(a.stop(h) && !a.is_playing(h) && a.seek(h, 0.5) && a.advance(1) && a.voice_snapshot(h)->position == 0.5);
  check(!a.advance(-1) && !a.seek(h, -1));
  check(
    a.play(h, {.loop_enable = true, .loop_start = 0.25, .loop_end = 1.0001, .resume_from_pause = true})
    && a.voice_snapshot(h)->position == 0.5
    && a.voice_snapshot(h)->play.loop_end == 1
  );
  check(
    a.stop(h) && a.play(h, {.start_time = 0.125, .resume_from_pause = false}) && a.voice_snapshot(h)->position == 0.125
  );
  check(
    a.stop(h) && a.play(h, {0, true, 0.25, 0.75, false}) && a.advance(100.875) && a.voice_snapshot(h)->position == 0.375
  );
  check(a.seek(h, 0.625) && a.advance(0.125) && a.voice_snapshot(h)->position == 0.25);
  check(a.seek(h, 0.75) && a.voice_snapshot(h)->position == 0.25);
  check(a.set_pan(h, -120) && a.voice_snapshot(h)->pan == -100 && a.set_volume(h, 150) && a.volume(h) == 100);
  check(a.set_volume(h, 50) && a.set_division(h, division::bgm) && a.set_division_volume(division::bgm, 50));
  check(std::abs(a.voice_snapshot(h)->gain - std::pow(10., -1998. / 2000.)) < 1e-10);
  check(std::abs(a.voice_snapshot(h, false)->gain - 0.25) < 1e-12);
  check(a.set_division(h, division::voice) && a.voice_snapshot(h)->division_volume == 100);
  check(a.set_fade(h, 20) && a.fade_rate(h) == 20 && a.advance(0.5) && a.volume(h) == 60);
  check(a.set_volume(h, 20) && a.set_fade_delete(h, 20) && a.fade_rate(h) == 20);
  check(a.advance(0.25) && a.volume(h) == 25);
  check(a.set_fade_delete(h, 0) && a.advance(0.25) && a.volume(h) == 25 && a.voice_snapshot(h)->fade_delete);
  check(a.set_volume(h, 20) && a.set_fade_delete(h, -20));
  for (int i = 0; i < 60; ++i) check(a.advance(1.0 / 60).has_value());
  check(!a.voice_snapshot(h));
  auto const h2 = create();
  check(h.index == h2.index && h.generation != h2.generation && !a.play(h));
  check(a.play(h2).has_value());
  for (int i = 0; i < 10; ++i) check(a.advance(0.1).has_value());
  check(!a.is_playing(h2) && a.voice_snapshot(h2)->position == 1);
  check(a.set_auto_delete(h2) && a.play(h2) && a.advance(1) && !a.voice_snapshot(h2));
  auto const h3 = create();
  check(a.set_auto_delete(h3) && a.play(h3) && a.stop(h3) && !a.destroy_voice(h3));
  auto const removed = create();
  check(a.destroy_voice(removed) && !a.destroy_voice(removed));
  auto h4 = create(), h5 = create();
  a.clear();
  check(!a.volume(h4) && !a.play(h5) && create() != h4);
}

// Same pre-gain samples as Channel::pump, read on a deterministic sample clock.
auto probe_wave(bool large) -> byte_buffer {
  std::vector<float> pcm(large ? ((1u << 20u) - 44) / sizeof(float) : 12000);
  for (std::size_t i = 0; i < pcm.size(); ++i)
    pcm[i] = static_cast<float>(
      std::sin(static_cast<double>(i) * 2 * std::numbers::pi / 48) * (i >= 48 && i < 192 ? 0.85 : 0.1)
    );
  auto const data = std::as_bytes(std::span(pcm));
  return wave(3, 32, {data.begin(), data.end()}, 48000);
}

auto style(byte_buffer const& bytes, StreamInfo const& stream) -> PlayParams {
  return {.retrigger_if_playing = stream.uses_static_buffer(bytes.size())};
}

auto tempo_probe() -> void {
  std::vector<float> signal(48000);
  for (std::size_t i = 0; i < signal.size(); ++i)
    signal[i] = .6f * static_cast<float>(std::sin(2 * std::numbers::pi * 440 * static_cast<double>(i) / 48000));
  auto const raw = std::as_bytes(std::span(signal));
  auto const wav = wave(3, 32, {raw.begin(), raw.end()}, 48000);
  for (auto rate: {44100u, 48000u, 88200u, 96000u, 192000u}) {
    AudioSystem offline{audio_output_mode::offline_pcm, {}, false, rate};
    auto        h = offline.create_voice(ByteSource::memory(wav)).value();
    check(offline.sample_rate(h) == 48000 && offline.output_status().sample_rate == rate);
    std::vector<float> samples(rate + 4);
    check(offline.play(h) && offline.render_offline(h, samples) == rate && !offline.is_playing(h));
    AudioSystem silent{audio_output_mode::silent_virtual_clock, {}, false, rate};
    check(silent.output_status().sample_rate == rate);
  }
  AudioSystem fallback{audio_output_mode::offline_pcm, {}, false, 1};
  check(fallback.create_voice(ByteSource::memory(wav)).has_value() && fallback.output_status().sample_rate == 48000);
  for (double speed: {.25, .5, 1., 2., 4.}) {
    AudioSystem        offline{audio_output_mode::offline_pcm, {}, false, 48000, speed};
    auto               h     = offline.create_voice(ByteSource::memory(wav)).value();
    auto const         count = static_cast<std::size_t>(48000. / speed);
    std::vector<float> samples(count + 32);
    check(offline.play(h) && offline.render_offline(h, samples) == count && !offline.is_playing(h));
    samples.resize(count);
    if (speed == 1.) check(samples == signal);
    unsigned crossings{};
    float    peak_delta{};
    for (std::size_t i = 1; i < count; ++i) {
      crossings += samples[i] > 0 && samples[i - 1] <= 0;
      peak_delta = ranges::max(peak_delta, std::abs(samples[i] - samples[i - 1]));
    }
    double const hz = crossings * speed;
    std::println("tempo={} frames={} pitch={} Hz max_delta={:.5f}", speed, count, hz, peak_delta);
    check(std::abs(hz - 440.) <= 5. && peak_delta < .1f);
    check(offline.play(h).has_value());
    std::array<float, 317> block{};
    for (std::size_t i = 0; i < count; i += block.size()) {
      auto n = ranges::min(block.size(), count - i);
      check(offline.render_offline(h, block) == n);
      check(ranges::equal(std::span(block).first(n), std::span(samples).subspan(i, n)));
    }
    check(offline.play(h, {.loop_enable = true, .loop_start = .1, .loop_end = .4}) && offline.seek(h, .38));
    std::vector<float> loop(4800);
    check(offline.render_offline(h, loop) == loop.size());
    auto expected = .1 + std::fmod(.28 + .1 * speed, .3);
    check(std::abs(offline.voice_snapshot(h)->position - expected) < 1e-8);
    AudioSystem silent{audio_output_mode::silent_virtual_clock, {}, false, 48000, speed};
    auto        v = silent.create_voice(ByteSource::memory(wav)).value();
    check(silent.play(v) && silent.set_frequency_ratio(v, 1.5f) && silent.advance(.1));
    check(std::abs(silent.voice_snapshot(v)->position - .15 * speed) < 1e-8);
  }
  AudioSystem           audio{audio_output_mode::offline_pcm};
  runtime::SoundCatalog catalog{audio};
  auto                  player =
    catalog.acquire("clock.wav", false, [&]() -> result<ByteSource> { return ByteSource::memory(wav); }).value();
  check(player->start_voice_playback() && player->set_frequency_ratio(2.f) && player->set_fade_state(-20));
  std::vector<VoiceActivity> voices;
  audio.read_activity(voices);
  VoiceHandle h{.index = 0, .generation = voices.front().generation};
  for (int i = 0; i < 30; ++i) check(catalog.update(true, 1. / 120).has_value());
  auto s = audio.voice_snapshot(h).value();
  check(std::abs(s.position - .5) < 1e-8 && std::abs(s.volume - 95) < 1e-8);
  std::vector<float> tail(14000);
  check(audio.render_offline(h, tail) == 12000 && !audio.is_playing(h));
  check(!audio.set_frequency_ratio(h, std::numeric_limits<float>::infinity()));
  check(audio.set_frequency_ratio(h, 0) && audio.voice_snapshot(h)->frequency_ratio > 0);
  check(audio.set_frequency_ratio(h, 2048) && audio.voice_snapshot(h)->frequency_ratio == 1024);
}

auto shared_se(byte_buffer const& bytes) -> void {
  AudioSystem           audio{audio_output_mode::offline_pcm};
  runtime::SoundCatalog catalog{audio};
  auto                  acquire = [&] {
    auto player =
      catalog.acquire("onset.ogg", false, [&]() -> result<ByteSource> { return ByteSource::memory(bytes); });
    check(player.has_value());
    return std::move(*player);
  };
  auto first = acquire(), survivor = acquire();
  check(first == survivor && first->start_voice_playback());
  std::vector<VoiceActivity> activity;
  audio.read_activity(activity);
  check(activity.size() == 1 && activity.front().playing);
  VoiceHandle const voice{.index = 0, .generation = activity.front().generation};
  check(first->mark_for_deletion() && !survivor->is_voice_playing());
  first.reset();
  check(catalog.update(true) && survivor.use_count() == 1);

  // The offline renderer advances the clock by the samples it consumes.
  std::array<float, 240> onset{};
  auto                   play = [&] {
    auto const before = audio.output_status().voices_played;
    check(survivor->start_voice_playback() && survivor->is_voice_playing());
    check(audio.output_status().voices_played == before + 1);
    check(audio.render_offline(voice, onset) == onset.size());
    check(ranges::any_of(onset, [](float v) { return std::abs(v) > .5f; }));
  };
  play();
  auto fresh = acquire();
  check(fresh != survivor && !fresh->is_voice_playing());
  check(survivor->mark_for_deletion() && survivor->is_voice_playing());
  check(fresh->start_voice_playback() && fresh->stop_voice_playback() && survivor->is_voice_playing());

  auto const before = audio.output_status().voices_played;
  auto const rest   = 4.0 / 60.0 - static_cast<double>(onset.size()) / survivor->sample_rate();
  for (int i = 0; i < 10; ++i) {
    check(audio.advance(rest).has_value());
    play();
  }
  check(audio.output_status().voices_played == before + 10);
  survivor.reset();
  check(!audio.voice_snapshot(voice) && fresh->start_voice_playback());
  std::println("Shared SE: retired voice replayed, 10/10 four-frame PCM onsets, independent replacement passed");
}

auto onsets(byte_buffer const& bytes, bool resident) -> void {
  for (unsigned interval: {1u, 2u, 3u, 4u}) {
    AudioSystem audio(audio_output_mode::offline_pcm);
    auto const  h      = audio.create_voice(ByteSource::memory(bytes)).value();
    auto const  stream = audio.voice_snapshot(h)->stream;
    auto const  p      = style(bytes, stream);
    check(stream.channels == 1 && stream.sample_rate == 48000 && p.retrigger_if_playing == resident);
    if (stream.codec == codec::ogg) check(stream.frames == (resident ? 96000 : 96001));
    constexpr unsigned triggers = 20;
    auto const         period   = interval * 800u;
    std::vector<float> pcm(period * triggers);
    for (unsigned n = 0; n < triggers; ++n) {
      auto const before = audio.voice_snapshot(h)->position;
      check(audio.play(h, p) && audio.voice_snapshot(h)->position == (resident ? 0 : before));
      check(audio.render_offline(h, std::span(pcm).subspan(period * n, period)) == period);
    }
    std::vector<unsigned> peaks;
    unsigned              quiet{}, longest{};
    for (unsigned i = 0; i < pcm.size(); ++i) {
      auto const level = std::abs(pcm[i]);
      check(std::isfinite(level));
      quiet   = level < 0.01F ? quiet + 1 : 0;
      longest = ranges::max(longest, quiet);
      if (level > 0.5F && (peaks.empty() || i - peaks.back() > 240)) peaks.push_back(i);
    }
    std::print(
      "PCM {} {} interval={:d} frames ({:d} samples) peaks={:d} quiet_max={:d}\n",
      stream.codec == codec::wav ? "wav" : "ogg",
      resident ? "static" : "stream",
      interval,
      period,
      peaks.size(),
      longest
    );
    check(peaks.size() == (resident ? triggers : 1u) && peaks[0] >= 48 && peaks[0] < 96 && longest < 48);
    for (std::size_t i = 1; i < peaks.size(); ++i) check(peaks[i] - peaks[i - 1] == period);
    check(audio.output_status().voices_played == peaks.size());
  }
}

auto sound_info(byte_buffer const& bytes, bool local) -> void {
  AudioSystem audio(audio_output_mode::offline_pcm);
  auto const  h      = audio.create_voice(ByteSource::memory(bytes)).value();
  auto const  stream = audio.voice_snapshot(h)->stream;
  auto const  rate   = static_cast<double>(stream.sample_rate);
  auto        p      = style(bytes, stream);
  check(p.retrigger_if_playing == local);
  p.loop_enable    = true;
  p.loop_start     = 39 / rate;
  p.loop_end       = 180 / rate;
  auto const start = local ? 39u : stream.sample_rate + 37u;
  auto const end   = start + (local ? 141u : 211u);
  apply_sound_info(p, (stream.sample_rate + 37) / rate, (stream.sample_rate + 248) / rate);
  check(p.loop_start == start / rate && p.loop_end == end / rate);
  auto               d = Decoder::open(ByteSource::memory(bytes), false);
  std::vector<float> ref(end * stream.channels), out(1013 * stream.channels);
  check(d && d->read(ref) == end);
  p.start_time = (end - 11) / rate;
  check(audio.play(h, p) && audio.render_offline(h, out) == 1013);
  for (std::size_t i = 0; i < out.size(); ++i) {
    auto const frame = start + ((end - 11 - start + i / stream.channels) % (end - start));
    check(std::abs(out[i] - ref[frame * stream.channels + i % stream.channels]) < 1e-5F);
  }
  auto const pos = audio.voice_snapshot(h)->position;
  check(audio.play(h, p) && audio.voice_snapshot(h)->position == (local ? *p.start_time : pos));
  check(audio.output_status().voices_played == (local ? 2u : 1u));
  check(audio.stop(h) && audio.set_auto_delete(h));
  check(audio.play(h, style(bytes, stream)) && audio.advance(0.01) && audio.is_playing(h));
  check(audio.play(h, style(bytes, stream)) && audio.is_playing(h));
  check(audio.advance(stream.duration()) && !audio.voice_snapshot(h));
}

auto controls(byte_buffer const& wav) -> void {
  for (auto rate: {0.01, 0.125, 0.25, 0.5, 1.0})
    check(std::abs(20 * std::log10(woo_gain(rate)) - 33.2 * std::log10(rate)) < 1e-10);
  check(woo_gain(0) == 0 && woo_gain(2) == 1);
  AudioSystem a;
  auto const  h           = a.create_voice(ByteSource::memory(wav)).value();
  // DirectSound SetVolume accepts a LONG. Check the four observed effect
  // levels and a pair where rounding each factor separately gives -642.
  auto        check_level = [&](double volume, double group, int hundredths) {
    check(a.set_volume(h, volume) && a.set_division_volume(division::se, group));
    auto const gain = a.voice_snapshot(h)->gain;
    check(std::abs(gain - std::pow(10., static_cast<double>(hundredths) / 2000.)) < 1e-10);
  };
  check_level(25, 100, -1998);
  check_level(35, 100, -1513);
  check_level(40, 100, -1321);
  check_level(50, 100, -999);
  check_level(80, 80, -643);
  check_level(100, 100, 0);
  check(a.set_division_volume(division::se, 0) && a.voice_snapshot(h)->gain == 0);
  check(a.set_division_volume(division::se, 100).has_value());
  check(
    a.set_pan(h, 110)
    && a.voice_snapshot(h)->right == 1
    && std::abs(a.voice_snapshot(h)->left - std::pow(10., -2.5)) < 1e-7
  );
  check(a.set_volume(h, 50) && a.set_division_volume(division::se, 50) && a.set_pan(h, -50));
  check(a.voice_snapshot(h)->left == 1 && std::abs(a.voice_snapshot(h)->right - std::pow(10., -625. / 2000)) < 1e-7);
  check(a.set_pan(h, 0) && a.voice_snapshot(h)->left == 1 && a.voice_snapshot(h)->right == 1);
  check(a.play(h, {.loop_enable = true}) && a.set_fade(h, -25) && a.advance(2) && a.volume(h) == 0 && a.is_playing(h));
  check(a.set_volume(h, 25) && a.set_fade_delete(h, -50) && a.advance(0.25) && a.volume(h) == 12.5);
  check(
    a.play(h, {.retrigger_if_playing = true})
    && a.volume(h) == 100
    && a.fade_rate(h) == 0
    && !a.voice_snapshot(h)->fade_delete
  );
}

auto playback_progressed(AudioSystem& audio, VoiceHandle h, double start = 0) -> bool {
  using namespace std::chrono_literals;
  auto const deadline = chrono::steady_clock::now() + 5s;
  while (auto state = audio.voice_snapshot(h)) {
    if (state->position > start) return true;
    check(chrono::steady_clock::now() < deadline);
    std::this_thread::sleep_for(1ms);
  }
  return false;
}

auto stress(byte_buffer const& bytes) -> void {
  AudioSystem audio(audio_output_mode::auto_xaudio2, {}, true);
  check(audio.set_division_volume(division::se, 0).has_value());
  auto const valid = [](auto result) { check(result || result.error() == error::invalid_handle); };
  for (unsigned round = 0; round < 32; ++round) {
    auto       drained = audio.output_status().source_starts;
    auto const h       = audio.create_voice(ByteSource::memory(bytes)).value();
    check(audio.set_volume(h, 0) && audio.play(h, {.loop_enable = true}));
    std::barrier sync(3);
    auto const   race_at = 32u + round * 2;
    std::jthread transport([&] {
      sync.arrive_and_wait();
      for (unsigned n = 0; n < 96; ++n) {
        if (n == race_at) sync.arrive_and_wait();
        valid(audio.play(h, {.retrigger_if_playing = true}));
        valid(audio.seek(h, 0.125));
        // Only device starts consume another source while Stop is pending.
        // Leave room for an in-flight start, the current pair and the replacement.
        if (audio.output_status().source_starts - drained >= 3) {
          if (playback_progressed(audio, h, 0.125)) drained = audio.output_status().source_starts;
          else check(!audio.voice_snapshot(h));
        }
        valid(audio.stop(h));
      }
    });
    std::jthread level([&] {
      sync.arrive_and_wait();
      for (unsigned n = 0; n < 96; ++n) {
        if (n == race_at) sync.arrive_and_wait();
        valid(audio.set_volume(h, n));
        valid(audio.set_pan(h, 50.0 - n));
        valid(audio.set_fade(h, -1));
        valid(audio.voice_snapshot(h));
      }
    });
    sync.arrive_and_wait();
    // Guarantee a live burst even when the destroyer wins every initial time slice.
    sync.arrive_and_wait();
    check(audio.destroy_voice(h).has_value());
    auto const next = audio.create_voice(ByteSource::memory(bytes)).value();
    check(next.index == h.index && next.generation != h.generation);
    transport.join();
    level.join();
    check(!audio.is_playing(next) && audio.volume(next) == 100 && audio.fade_rate(next) == 0);
    // Keep the destroy race inside each round. Allow asynchronous flushes to drain between rounds.
    check(audio.play(next, {.loop_enable = true}).has_value());
    check(playback_progressed(audio, next));
    check(audio.destroy_voice(next).has_value());
  }
  std::barrier closing{2};
  std::jthread stop{[&] {
    closing.arrive_and_wait();
    audio.quiesce();
  }};
  closing.arrive_and_wait();
  audio.quiesce();
  stop.join();
  auto const s = audio.output_status();
  std::print(
    "stress rounds=32 sources={:d} released={:d} HRESULT=0x{:08X}\n",
    s.source_voices_created,
    s.source_voices_destroyed,
    static_cast<unsigned>(s.hresult)
  );
  check(
    s.source_voices_created == s.source_voices_destroyed
    && (s.mode != audio_output_mode::auto_xaudio2 || (!s.hresult && s.source_voices_created <= 8))
  );
}

void peak_limiter() {
  auto* limiter = dnc_create_peak_limiter();
  check(limiter);
  constexpr GUID iid{
    0xa410b984, 0x9839, 0x4819, {0xa0, 0xbe, 0x28, 0x56, 0xae, 0x6b, 0x3a, 0xdb}
  };
  constexpr GUID unknown{
    0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}
  };
  void* alias{};
  for (auto const& id: {iid, unknown}) {
    check(IXAPO_QueryInterface(limiter, id, &alias) == S_OK && alias == limiter);
    check(IXAPO_Release(static_cast<IXAPO*>(alias)) == 1);
  }
  check(IXAPO_QueryInterface(limiter, GUID{}, &alias) == E_NOINTERFACE && !alias);
  XAPO_REGISTRATION_PROPERTIES* props{};
  check(IXAPO_GetRegistrationProperties(limiter, &props) == S_OK && props && props->Flags == 0x3f);
  check(
    props->MinInputBufferCount == 1
    && props->MaxInputBufferCount == 1
    && props->MinOutputBufferCount == 1
    && props->MaxOutputBufferCount == 1
  );
  CoTaskMemFree(props);
  WAVEFORMATEX  wave{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 384000, 8, 32, 0};
  WAVEFORMATEX  wrong{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
  WAVEFORMATEX* suggested{};
  check(IXAPO_IsInputFormatSupported(limiter, &wave, &wrong, &suggested) == MAKE_HRESULT(SEVERITY_ERROR, 0x897, 1));
  check(suggested && suggested->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && suggested->wBitsPerSample == 32);
  CoTaskMemFree(suggested);
  WAVEFORMATEXTENSIBLE ex{};
  ex.Format                      = {WAVE_FORMAT_EXTENSIBLE, 2, 48000, 384000, 8, 32, 22};
  ex.Samples.wValidBitsPerSample = 32;
  ex.SubFormat                   = {
    3, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}
  };
  check(IXAPO_IsOutputFormatSupported(limiter, &wave, &ex.Format, nullptr) == S_OK);
  constexpr UINT32                      count = 480;
  XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS params{&wave, count};
  check(IXAPO_LockForProcess(limiter, 1, &params, 1, &params) == S_OK);
  check(IXAPO_CalcOutputFrames(limiter, count) == count && IXAPO_CalcInputFrames(limiter, count) == count);
  engine::audio::PeakLimiterDsp dsp(wave.nSamplesPerSec);
  auto const                    process = [&](std::span<float> samples, bool enabled = true) {
    auto                           n = static_cast<UINT32>(samples.size() / 2);
    XAPO_PROCESS_BUFFER_PARAMETERS in{samples.data(), XAPO_BUFFER_VALID, n}, out{samples.data(), XAPO_BUFFER_SILENT, 0};
    std::vector<float>             direct(samples.begin(), samples.end());
    if (enabled) {
      auto const split = samples.size() / 6 * 2;
      dsp.process(std::span(direct).first(split));
      dsp.process(std::span(direct).subspan(split));
    } else dsp.reset();
    IXAPO_Process(limiter, 1, &in, 1, &out, enabled);
    check(ranges::equal(samples, direct));
    check(out.ValidFrameCount == n && out.BufferFlags == XAPO_BUFFER_VALID);
  };
  alignas(16) std::array<float, count * 2> block;
  auto const phase = [](unsigned i) { return static_cast<double>(i) * 2 * std::numbers::pi / 48000; };
  for (float amplitude: {.001f, .1f, .5f, .95f}) {
    float max_error{};
    for (unsigned j = 0; j < 60; ++j) {
      for (unsigned i = 0; i < count; ++i)
        block[i * 2] = block[i * 2 + 1] = amplitude * static_cast<float>(std::sin(500 * phase(j * count + i)));
      auto const original = block;
      process(block);
      for (std::size_t i = 0; i < block.size(); ++i)
        max_error = ranges::max(max_error, std::abs(block[i] - original[i]));
      check(block == original);
    }
    std::print("peak_test,tone,{:.6f},{:.6f},{:.9g},0\n", amplitude, amplitude, max_error);
  }
  std::array<float, 16> impulse{};
  impulse[0]       = .5f;
  auto const exact = impulse;
  process(impulse);
  check(impulse == exact);
  std::println("peak_test,impulse,0.5,0.5,0,0");
  float before{}, after{};
  for (unsigned j = 0; j < 60; ++j) {
    for (unsigned i = 0; i < count; ++i) {
      auto const x = phase(j * count + i);
      auto const v =
        .5f * static_cast<float>(std::sin(500 * x)) + static_cast<float>(std::sin(1000 * x) + std::sin(1500 * x));
      before       = ranges::max(before, std::abs(v));
      block[i * 2] = block[i * 2 + 1] = v;
    }
    process(block);
    for (auto v: block) {
      check(std::isfinite(v) && std::abs(v) <= 1);
      after = ranges::max(after, std::abs(v));
    }
  }
  check(before > 2.19f && after > .99999f);
  std::print("peak_test,overload,{:.9g},{:.9g},,0\n", before, after);
  dsp.reset();
  IXAPO_Reset(limiter);
  std::array stereo{2.f, .5f};
  process(stereo);
  check(stereo[0] == 1 && std::abs(stereo[1] / stereo[0] - .25f) < 1e-5f);
  std::print("peak_test,stereo,2,{:.9g},{:.9g},0\n", stereo[0], stereo[1] / stereo[0]);
  // A low constant pilot in R makes gain observable at L's zero crossings.
  float    previous = .5f, largest{};
  unsigned crossing{};
  for (unsigned j = 0; j < 40; ++j) {
    for (unsigned i = 0; i < count; ++i) {
      block[2 * i]     = .5f * static_cast<float>(std::sin(500 * phase(j * count + i)));
      block[2 * i + 1] = .25f;
    }
    process(block);
    for (unsigned i = 0; i < count; ++i) {
      auto const gain = block[i * 2 + 1] * 4;
      check(gain >= previous && gain <= 1);
      largest  = ranges::max(largest, gain - previous);
      previous = gain;
      if (!crossing && gain >= .99f) crossing = j * count + i + 1;
    }
  }
  check(crossing > 0 && crossing <= 14400 && previous >= .99f && largest < .0002f);
  std::print("peak_test,recover,0.5,{:.9g},{:.9g},{:.6f}\n", previous, largest, static_cast<double>(crossing) / 48);
  stereo = {2, .5f};
  process(stereo);
  for (unsigned i = 0; i < 30; ++i) {
    XAPO_PROCESS_BUFFER_PARAMETERS in{nullptr, XAPO_BUFFER_SILENT, count}, out{};
    IXAPO_Process(limiter, 1, &in, 1, &out, TRUE);
    dsp.silence(count);
    check(out.BufferFlags == XAPO_BUFFER_SILENT && out.ValidFrameCount == count);
  }
  stereo = {.5f, .5f};
  process(stereo);
  check(stereo[0] >= .495f && stereo[0] <= .5f);
  std::print("peak_test,silence,0.5,{:.9g},,300\n", 2 * stereo[0]);
  stereo = {2, .5f};
  process(stereo, false);
  check(stereo[0] == 2);
  std::array dirty{
    std::numeric_limits<float>::quiet_NaN(),
    std::numeric_limits<float>::infinity(),
    -std::numeric_limits<float>::infinity(),
    .125f,
    .5f,
    .25f
  };
  process(dirty);
  check(dirty == std::array{0.f, 0.f, 0.f, .125f, .5f, .25f});
  std::println("peak_test,nonfinite,3,0,0,0");
  IXAPO_UnlockForProcess(limiter);
  check(IXAPO_Release(limiter) == 0);
}

auto device_tempo(byte_buffer const& bytes) -> void {
  using namespace std::chrono_literals;
  for (auto rate: {96000u, 1u}) {
    AudioSystem device{audio_output_mode::auto_xaudio2, {}, true, rate, 4.};
    for (int i = 0; i < 1000 && !device.output_status().ready; ++i) std::this_thread::sleep_for(2ms);
    auto initial = device.output_status();
    check(initial.ready);
    if (initial.mode != audio_output_mode::auto_xaudio2) {
      std::println("tempo device unavailable HRESULT={:08X}", static_cast<unsigned>(initial.hresult));
      continue;
    }
    check(initial.sample_rate >= 1000 && initial.limiter_active);
    std::array<VoiceHandle, 8> voices{};
    for (auto& voice: voices) voice = device.create_voice(ByteSource::memory(bytes)).value();
    auto const start = chrono::steady_clock::now();
    for (auto voice: voices) check(device.play(voice, {.loop_enable = true}).has_value());
    check(playback_progressed(device, voices.front()));
    auto const elapsed = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - start);
    check(device.set_frequency_ratio(voices.back(), 1.25f).has_value());
    std::this_thread::sleep_for(120ms);
    auto status = device.output_status();
    check(status.mode == audio_output_mode::auto_xaudio2 && !status.hresult && status.source_starts == voices.size());
    std::println(
      "XAudio2 requested={} actual={} Hz tempo=4 voices={} first_progress_ms={} submitted={} frames={}",
      rate,
      status.sample_rate,
      status.source_starts,
      elapsed.count(),
      status.buffers_submitted,
      status.frames_played
    );
  }
}

auto hardware(byte_buffer const& bytes) -> void {
  using namespace std::chrono_literals;
  AudioSystem a(audio_output_mode::auto_xaudio2, {}, true);
  auto        h = a.create_voice(ByteSource::memory(bytes));
  check(h && a.set_volume(*h, 0) && a.set_pan(*h, -25) && a.play(*h, {.loop_enable = true}));
  check(playback_progressed(a, *h));
  auto status = a.output_status();
  std::print(
    "output={} HRESULT=0x{:08X} submitted={:d} played={:d}\n",
    status.mode == audio_output_mode::auto_xaudio2 ? "XAudio2" : "silent_virtual_clock",
    static_cast<unsigned>(status.hresult),
    status.buffers_submitted,
    status.frames_played
  );
  check(status.ready && a.voice_snapshot(*h)->position > 0);
  if (status.mode == audio_output_mode::auto_xaudio2)
    check(!status.hresult && status.buffers_submitted >= 3 && status.frames_played > 0);
  else check(status.hresult < 0);
  if (status.mode == audio_output_mode::auto_xaudio2) {
    check(status.limiter_active && status.submix_voices_created == 4 && status.commits);
    check(a.set_division_volume(division::bgm, 50) && a.set_division(*h, division::bgm));
    auto const expected = static_cast<float>(woo_gain(.5));
    for (unsigned i = 0; i < 500 && !a.output_status().reroutes; ++i) std::this_thread::sleep_for(2ms);
    check(a.output_status().reroutes && a.output_status().division_gains[0] == expected);
    check(a.set_volume(*h, 50) && std::abs(a.voice_snapshot(*h)->gain - std::pow(10., -1998. / 2000.)) < 1e-7);
    check(a.set_division(*h, division::voice).has_value());
    check(a.set_volume(*h, 0).has_value());
    auto p = style(bytes, a.voice_snapshot(*h)->stream);
    check(p.retrigger_if_playing);
    p.loop_enable                               = true;
    constexpr unsigned                    count = 10u;
    constexpr std::array<unsigned, count> intervals{1, 1, 2, 2, 3, 3, 4, 4, 6, 6};
    for (unsigned i = 0; i < count; ++i) {
      check(a.play(*h, p).has_value());
      auto const frames = intervals[i];
      std::this_thread::sleep_for(chrono::duration<double>(frames / 60.0));
      check(playback_progressed(a, *h));
    }
    auto const current = a.output_status();
    std::print(
      "{:d}/{:d} retriggers started, {:d} voices\n",
      current.source_starts - status.source_starts,
      count,
      current.source_voices_created
    );
    check(
      current.source_starts == status.source_starts + count
      && current.source_voices_created == 2
      && current.mode == audio_output_mode::auto_xaudio2
      && !current.hresult
    );
  }
  check(a.stop(*h) && !a.is_playing(*h) && a.play(*h));
  check(playback_progressed(a, *h));
  check(a.seek(*h, 0.125).has_value());
  check(playback_progressed(a, *h, 0.125));
  auto const stream = a.voice_snapshot(*h)->stream;
  auto const tail   = stream.duration() - 250.25 / stream.sample_rate;
  check(a.set_auto_delete(*h) && a.seek(*h, tail));
  for (int i = 0; i < 1000 && a.is_playing(*h); ++i) std::this_thread::sleep_for(2ms);
  check(!a.voice_snapshot(*h));
  auto const active = a.create_voice(ByteSource::memory(bytes));
  check(active && a.set_volume(*active, 0) && a.play(*active, {.loop_enable = true}));
  check(playback_progressed(a, *active));  // Shut down while a voice is still queued.
  a.set_suspended(true);
  auto const paused_at = a.voice_snapshot(*active)->position;
  std::this_thread::sleep_for(35ms);
  check(a.voice_snapshot(*active)->position == paused_at);
  a.set_suspended(false);
  check(playback_progressed(a, *active, paused_at));
  a.set_suspended(true);
  a.quiesce();
  if (status.mode == audio_output_mode::auto_xaudio2) {
    auto const done = a.output_status();
    check(done.submix_voices_created == done.submix_voices_destroyed && done.commits > status.commits);
    std::print(
      "submix={:d}/{:d} limiter={:d} commits={:d} routes={:d}\n",
      done.submix_voices_created,
      done.submix_voices_destroyed,
      done.limiter_active,
      done.commits,
      done.reroutes
    );
    std::print(
      "shutdown created={:d} released={:d} HRESULT=0x{:08X}\n",
      done.source_voices_created,
      done.source_voices_destroyed,
      static_cast<unsigned>(done.hresult)
    );
    check(
      done.source_voices_created == 2 && done.source_voices_created == done.source_voices_destroyed && !done.hresult
    );
  }
}

auto patch_ogg_crc(std::span<std::byte> page) -> void {
  for (std::size_t i = 22; i < 26; ++i) page[i] = std::byte{0};
  std::uint32_t crc{};
  for (auto const b: page) {
    crc ^= static_cast<std::uint32_t>(std::to_integer<unsigned char>(b)) << 24U;
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 0x80000000U) ? ((crc << 1U) ^ 0x04c11db7U) : (crc << 1U);
  }
  for (std::size_t i = 0; i < 4; ++i) page[22 + i] = static_cast<std::byte>((crc >> (i * 8)) & 0xFFU);
}

auto ogg_page_size(std::span<std::byte const> rest) -> std::size_t {
  check(rest.size() >= 27);
  auto const segments = std::to_integer<std::size_t>(rest[26]);
  check(rest.size() >= 27 + segments);
  std::size_t body{};
  for (std::size_t i = 0; i < segments; ++i) body += std::to_integer<std::size_t>(rest[27 + i]);
  check(rest.size() >= 27 + segments + body);
  return 27 + segments + body;
}

auto invalid_rate_isolation(byte_buffer const& valid_wav) -> void {
  using namespace std::chrono_literals;
  byte_buffer pcm_low(1000, std::byte{0});
  for (std::size_t i = 1; i < pcm_low.size(); i += 2) pcm_low[i] = std::byte{0x20};
  auto const wav_500 = wave(1, 16, pcm_low, 500);
  check(Decoder::open(ByteSource::memory(wav_500)).has_value());
  check(!Decoder::open(ByteSource::memory(wave(1, 16, pcm_low, 384001))));

  AudioSystem sys(audio_output_mode::auto_xaudio2, {}, true);
  auto const  bad  = sys.create_voice(ByteSource::memory(wav_500));
  auto const  good = sys.create_voice(ByteSource::memory(valid_wav));
  check(bad && good && sys.set_volume(*bad, 0) && sys.set_volume(*good, 0));
  for (int i = 0; i < 500 && !sys.output_status().ready; ++i) std::this_thread::sleep_for(2ms);
  auto const initial = sys.output_status();
  check(initial.ready);
  check(sys.play(*bad) && sys.play(*good, {.loop_enable = true}));
  for (int i = 0; i < 2500 && sys.voice_snapshot(*good)->position == 0; ++i) std::this_thread::sleep_for(2ms);
  if (initial.mode == audio_output_mode::auto_xaudio2) {
    for (int i = 0; i < 500 && sys.is_playing(*bad); ++i) std::this_thread::sleep_for(2ms);
    auto const after = sys.output_status();
    check(after.mode == audio_output_mode::auto_xaudio2 && after.ready);
    check(!sys.is_playing(*bad) && sys.is_playing(*good));
    check(after.frames_played > 0 && sys.voice_snapshot(*good)->position > 0);
    check(sys.set_auto_delete(*bad) && sys.play(*bad));
    for (int i = 0; i < 500 && sys.voice_snapshot(*bad); ++i) std::this_thread::sleep_for(2ms);
    check(!sys.voice_snapshot(*bad) && sys.output_mode() == audio_output_mode::auto_xaudio2 && sys.is_playing(*good));
  } else {
    check(sys.voice_snapshot(*good)->position > 0);
  }
  sys.quiesce();
  auto const done = sys.output_status();
  check(done.source_voices_created == done.source_voices_destroyed);
}

auto granule_regression(byte_buffer const& original) -> void {
  std::vector<std::size_t> pages;
  for (std::size_t i = 0; i < original.size(); i += ogg_page_size(std::span(original).subspan(i))) pages.push_back(i);
  check(pages.size() == 4);
  auto patch = [&](byte_buffer& copy, unsigned page, unsigned value) {
    auto part = std::span(copy).subspan(pages[page]);
    for (unsigned i = 0; i < 8; ++i) part[i + 6] = static_cast<std::byte>(std::uint64_t{value} >> (8 * i));
    patch_ogg_crc(part.first(ogg_page_size(part)));
  };
  for (unsigned granule: {48830U, 48834U}) {
    auto copy = original;
    patch(copy, 2, granule);
    auto d = Decoder::open(ByteSource::memory(copy), false);
    check(d.has_value());
    std::vector<float> pcm(96000 * d->info().channels);
    auto               n = d->read(pcm);
    check(n && *n >= 95990 && d->tell() == *n);
    check(d->seek(95990) && d->tell() == 95990);
  }
  auto copy = original;
  patch(copy, 3, 98000);
  auto d = Decoder::open(ByteSource::memory(copy), false);
  check(d && d->info().frames == 98000);
  std::vector<float> pcm(98000 * d->info().channels);
  auto               got = d->read(pcm);
  check(got && *got > 95000 && *got < 98000);
  check(d->read(pcm, {0, 98000}) == 98000);
  auto stuck = d->read(pcm, {97999, 98000});
  check(!stuck && stuck.error() == error::invalid_stream);
  patch(copy, 2, 46000);
  patch(copy, 3, 96000);
  auto cached = Decoder::open(ByteSource::memory(copy));
  check(cached && cached->info().frames < 96000);
  // Consecutive discontinuities with no PCM between them exhaust the hole retry budget.
  copy = original;
  copy.resize(pages.back());
  for (unsigned i = 0; i < 7; ++i) {
    auto offset = copy.size();
    copy.insert_range(copy.end(), std::span(original).subspan(pages.back(), 27));
    auto empty = std::span(copy).subspan(offset);
    empty[5] = empty[26] = std::byte{};
    empty[18]            = std::byte(5 + 2 * i);
    patch_ogg_crc(empty);
  }
  copy.insert_range(copy.end(), std::span(original).subspan(pages.back()));
  auto broken = Decoder::open(ByteSource::memory(copy), false);
  check(broken.has_value());
  auto result = broken->read(pcm);
  check(!result && result.error() == error::invalid_stream);
  check(!Decoder::open(ByteSource::memory(copy)));
}

auto crafted_ogg_static_buffer_cap(byte_buffer const& ogg) -> void {
  auto const page0_len = ogg_page_size(ogg);
  auto const seg0      = std::to_integer<std::size_t>(ogg[26]);
  auto const body0     = 27 + seg0;
  check(body0 + 30 <= page0_len && ogg[body0] == std::byte{1} && ogg[body0 + 1] == std::byte{'v'});

  std::size_t offset{}, last_offset{};
  while (offset < ogg.size()) {
    last_offset = offset;
    offset     += ogg_page_size(std::span(ogg).subspan(offset));
  }
  auto const last_len = ogg_page_size(std::span(ogg).subspan(last_offset));

  // Reject out-of-range sample rate (> 384000) cleanly.
  {
    auto          buf = ogg;
    std::uint32_t rate{500000U};
    for (std::size_t i = 0; i < 4; ++i) buf[body0 + 12 + i] = static_cast<std::byte>((rate >> (i * 8)) & 0xFFU);
    patch_ogg_crc(std::span(buf).first(page0_len));
    auto const d = Decoder::open(ByteSource::memory(buf));
    check(!d && d.error() == error::invalid_stream);
  }

  // Reject out-of-range channels (> 64) cleanly.
  {
    auto buf        = ogg;
    buf[body0 + 11] = std::byte{65};
    patch_ogg_crc(std::span(buf).first(page0_len));
    auto const d = Decoder::open(ByteSource::memory(buf));
    check(!d);
  }

  // Valid header whose decoded size exceeds 16 MiB falls back to streaming without OOM.
  {
    auto          buf = ogg;
    std::uint32_t rate{384000U};
    for (std::size_t i = 0; i < 4; ++i) buf[body0 + 12 + i] = static_cast<std::byte>((rate >> (i * 8)) & 0xFFU);
    patch_ogg_crc(std::span(buf).first(page0_len));
    std::uint64_t frames{3000000ULL};
    for (std::size_t i = 0; i < 8; ++i) buf[last_offset + 6 + i] = static_cast<std::byte>((frames >> (i * 8)) & 0xFFU);
    patch_ogg_crc(std::span(buf).subspan(last_offset, last_len));
    auto d = Decoder::open(ByteSource::memory(buf));
    check(d && d->info().sample_rate == 384000 && d->info().frames == 3000000);
    check(!d->info().uses_static_buffer(buf.size()));
    std::vector<float> pcm(128 * d->info().channels);
    check(d->read(pcm) == 128);
  }

  check(!StreamInfo{codec::ogg, 384000, 64, 768000}.uses_static_buffer(1024));
  check(!StreamInfo{codec::ogg, 384000, 64, std::numeric_limits<std::uint64_t>::max()}.uses_static_buffer(1024));
  check(StreamInfo{codec::ogg, 48000, 2, 1ULL << 21}.decoded_bytes_within(max_static_buffer_bytes));
  check(!StreamInfo{codec::ogg, 48000, 2, (1ULL << 21) + 1}.decoded_bytes_within(max_static_buffer_bytes));
}

auto shared_sound_binding() -> void {
  auto const wav = wave(1, 16, byte_buffer(1600));
  for (bool next_frame: {false, true}) {
    AudioSystem               audio{audio_output_mode::silent_virtual_clock};
    runtime::SoundCatalog     catalog{audio};
    script::DxSoundState      obj;
    script::SoundReservations queue;
    auto                      load_play = [&](std::string path) {
      check(obj.load(std::move(path), [&](auto const& name) {
        return catalog.acquire(name, false, [&]() -> result<ByteSource> { return ByteSource::memory(wav); }, true)
          .value();
      }));
      queue.reserve(obj.get_player(), obj.play_style_ref());
      return obj.get_player();
    };
    auto first = load_play("a");
    if (next_frame) check(queue.flush_sounds() && catalog.update(true, 0.02));
    auto replaced = load_play("b");
    auto last     = load_play("b");
    check(last != replaced && queue.reserved(replaced) && queue.reserved(last));
    queue.cancel(replaced);
    check(queue.reserved(last));
    check(queue.flush_sounds() && audio.output_status().voices_played == 2);
    check(first->is_voice_playing() && last->is_voice_playing() && !replaced->is_voice_playing());
    check(catalog.update(true, 0.07) && first->is_voice_playing());
    check(catalog.update(true, 0.04) && !first->is_voice_playing());
    queue.reserve(last, obj.play_style_ref());
    queue.cancel_path(replaced);
    check(!queue.reserved(last) && queue.flush_sounds() && audio.output_status().voices_played == 2);
    auto const snap = first->snapshot();
    check(snap && snap->position == snap->stream.duration());
    std::println(
      "shared SE next_frame={} reservations=3 starts={} first_end={}",
      next_frame,
      audio.output_status().voices_played,
      snap->position
    );
  }
}

auto static_pcm_cache() -> void {
  AudioSystem           audio{audio_output_mode::offline_pcm};
  runtime::SoundCatalog catalog{audio};
  auto const            wav = wave(1, 16, byte_buffer(1600));
  unsigned              opens{};
  auto                  load = [&](std::string const& path, byte_buffer const& bytes) {
    return catalog
      .acquire(
        path,
        false,
        [&]() -> result<ByteSource> {
      ++opens;
      return ByteSource::memory(bytes);
    },
        true
      )
      .value();
  };
  auto first  = load("one", wav);
  auto second = load("one", wav);
  check(first != second && first->start_voice_playback() && second->start_voice_playback());
  check(first->set_volume_rate(12) && first->set_pan_rate(40) && first->set_sound_division(2));
  check(first->stop_voice_playback() && second->is_voice_playing());
  first.reset();
  auto next = load("one", wav);
  auto snap = next->snapshot();
  check(snap && !snap->playing && snap->volume == 100 && snap->pan == 0 && snap->division == division::se);
  auto       stats  = catalog.cache_stats();
  auto const output = audio.output_status();
  check(opens == 1 && output.static_decodes == 1 && output.voices_created == 2);
  check(stats.hits == 1 && stats.reuses == 1 && stats.entries == 1 && stats.bytes == 800 * sizeof(float));
  std::println(
    "static WAV opens={} decodes={} voices={} hits={} reuses={}",
    opens,
    output.static_decodes,
    output.voices_created,
    stats.hits,
    stats.reuses
  );
  for (std::uint32_t i{}; i < limit::max_static_audio_cache_entries; ++i)
    check(load(std::to_string(i), wav) != nullptr);
  check(catalog.update(false) && catalog.cache_stats().entries == limit::max_static_audio_cache_entries);
  check(second->is_voice_playing());
  auto const full  = wave(1, 8, byte_buffer((1u << 20) - 64));
  auto const bytes = (full.size() - 44) * sizeof(float);
  for (std::size_t i{}; i <= limit::max_static_audio_cache_bytes / bytes; ++i) {
    check(load(std::format("large{}", i), full) != nullptr);
    check(catalog.update(false) && catalog.cache_stats().bytes <= limit::max_static_audio_cache_bytes);
  }
  stats = catalog.cache_stats();
  check(stats.entries == limit::max_static_audio_cache_bytes / bytes && stats.bytes == stats.entries * bytes);
  std::println(
    "static WAV entry cap={} after byte eviction entries={} bytes={}",
    limit::max_static_audio_cache_entries,
    stats.entries,
    stats.bytes
  );
  check(second->is_voice_playing() && catalog.clear() && catalog.cache_stats().bytes == 0);
}

auto isolated_voice_and_fade(byte_buffer const& wav) -> void {
  AudioSystem           audio{audio_output_mode::silent_virtual_clock};
  runtime::SoundCatalog catalog{audio};
  int                   opens{};
  auto                  open = [&]() -> result<ByteSource> {
    ++opens;
    return ByteSource::owned(wav);
  };
  auto global = catalog.acquire("same", true, open, true).value();
  auto first  = catalog.acquire("same", false, open, true).value();
  auto second = catalog.acquire("same", false, open, true).value();
  check(opens == 1 && global != first && first != second && second != global);
  runtime::SoundPlayerState::PlayStyle style;
  style.set_loop_enable(true);
  check(
    global->start_voice_playback(style) && first->start_voice_playback(style) && second->start_voice_playback(style)
  );
  check(first->stop_voice_playback() && global->is_voice_playing() && second->is_voice_playing());
  check(catalog.fade_all() && catalog.update(true, 1.0));
  check(second->get_fade_volume_rate() == -20 && second->get_volume_rate() == 80);
  for (int i{}; i < 4; ++i) check(catalog.update(true, 1.0).has_value());
  check(!second->snapshot() && !global->snapshot() && !first->snapshot());
  auto tiny = wave(1, 16, byte_buffer(3));
  tiny.push_back(std::byte{1});
  tiny[4]    = static_cast<std::byte>(tiny.size() - 8);
  auto small = catalog.acquire("tiny", false, [&]() -> result<ByteSource> { return ByteSource::owned(tiny); });
  check(small && (*small)->snapshot()->stream.frames == 1);
  auto bad = catalog.acquire("bad", false, []() -> result<ByteSource> { return ByteSource::owned(byte_buffer(8)); });
  check(!bad && bad.error() == error::invalid_stream);
  auto missing =
    catalog.acquire("none", false, []() -> result<ByteSource> { return std::unexpected(error::read_failed); });
  check(!missing && missing.error() == error::read_failed);
}

auto subsample_loop_and_resume(byte_buffer const& wav) -> void {
  EngineContext context;
  auto&         a        = context.audio;
  auto const    h        = a.create_voice(ByteSource::memory(wav)).value();
  auto          disabled = [&](double start, double end) {
    check(a.play(h, {.loop_enable = true, .loop_start = start, .loop_end = end}).has_value());
    check(a.is_playing(h) && !a.voice_snapshot(h)->play.loop_enable && a.stop(h));
  };
  disabled(0.0, 0.00001);
  disabled(0.50001, 0.50004);
  disabled(0.99999, 0.0);
  disabled(0.5, 0.25);
  disabled(1.0, 2.0);
  check(a.play(h, {.start_time = 2.0}) && a.voice_snapshot(h)->position == 7999.0 / 8000 && a.stop(h));
  check(a.play(h, {.start_time = 0.0, .resume_from_pause = true}) && a.voice_snapshot(h)->position == 0 && a.stop(h));

  check(a.play(h) && a.advance(0.8) && a.stop(h));
  check(a.play(h, {.loop_enable = true, .loop_start = 0.25, .loop_end = 0.75, .resume_from_pause = true}).has_value());
  check(a.is_playing(h));
  auto const pos = a.voice_snapshot(h)->position;
  check(pos >= 0.25 && pos < 0.75 && std::abs(pos - 0.30) < 1e-12);
  check(a.stop(h) && a.seek(h, 0.75));
  check(a.play(h, {.loop_enable = true, .loop_start = 0.25, .loop_end = 0.75, .resume_from_pause = true}).has_value());
  check(a.is_playing(h) && a.voice_snapshot(h)->position == 0.25);

  AudioSystem offline(audio_output_mode::offline_pcm);
  auto const  oh = offline.create_voice(ByteSource::memory(wav)).value();
  check(offline.play(oh, {.loop_enable = true, .loop_start = 0.50001, .loop_end = 0.50004}).has_value());
  check(!offline.voice_snapshot(oh)->play.loop_enable && offline.stop(oh));
  check(offline.play(oh, {.loop_enable = true, .loop_start = 0.25, .loop_end = 12}).has_value());
  std::array<float, 16> samples{};
  check(offline.render_offline(oh, samples) == samples.size());
  check(ranges::any_of(samples, [](float s) { return s != 0; }) && offline.stop(oh));
  check(offline.play(oh, {.loop_enable = true, .loop_start = 0.0, .loop_end = 1.0 / 8000.0}).has_value());
  std::vector<float> out(16);
  check(offline.render_offline(oh, out) == 16);
  for (float s: out) check(s == out[0]);
}

auto midi_rejection() -> void {
  byte_buffer midi{std::byte{'M'},  std::byte{'T'},  std::byte{'h'},  std::byte{'d'},  std::byte{0},    std::byte{0},
                   std::byte{0},    std::byte{6},    std::byte{0},    std::byte{0},    std::byte{0},    std::byte{1},
                   std::byte{0x01}, std::byte{0xe0}, std::byte{'M'},  std::byte{'T'},  std::byte{'r'},  std::byte{'k'},
                   std::byte{0},    std::byte{0},    std::byte{0},    std::byte{8},    std::byte{0xFF}, std::byte{0xFB},
                   std::byte{0x90}, std::byte{0x00}, std::byte{0x00}, std::byte{0x2F}, std::byte{0x00}};
  midi.resize(128, std::byte{0});
  auto const d = Decoder::open(ByteSource::memory(midi));
  check(!d && d.error() == error::unsupported_format);
}

auto odd_sized_final_wav_chunk() -> void {
  byte_buffer bytes;
  auto const  put = [&](unsigned v, unsigned n = 4) {
    for (unsigned i = 0; i < n; ++i) bytes.push_back(static_cast<std::byte>(v >> (i * 8)));
  };
  put(0x46464952);
  put(39U);
  put(0x45564157);
  put(0x20746d66);
  put(16U);
  put(1U, 2);
  put(1U, 2);
  put(8000U);
  put(8000U);
  put(1U, 2);
  put(8U, 2);
  put(0x61746164);
  put(3U);
  bytes.push_back(std::byte{0});
  bytes.push_back(std::byte{128});
  bytes.push_back(std::byte{192});
  check(bytes.size() == 47);

  auto d = Decoder::open(ByteSource::memory(bytes));
  check(d && d->info().frames == 3 && d->info().channels == 1);
  std::vector<float> out(3);
  check(d->read(out) == 3 && out[0] == -1.0F && out[1] == 0.0F && out[2] == 0.5F);

  bytes[4]        = std::byte{42};
  auto overstated = Decoder::open(ByteSource::memory(bytes));
  check(overstated && overstated->read(out) == 3 && out[2] == 0.5F);
  auto truncated = bytes;
  truncated.pop_back();
  check(!Decoder::open(ByteSource::memory(truncated)));

  byte_buffer with_tail  = wave(1, 8, {std::byte{0}, std::byte{128}, std::byte{192}, std::byte{128}});
  auto const  append_tag = [&](unsigned tag, unsigned sz) {
    for (unsigned i = 0; i < 4; ++i) with_tail.push_back(static_cast<std::byte>(tag >> (i * 8)));
    for (unsigned i = 0; i < 4; ++i) with_tail.push_back(static_cast<std::byte>(sz >> (i * 8)));
  };
  append_tag(0x5453494CU, 3U);
  with_tail.push_back(std::byte{'a'});
  with_tail.push_back(std::byte{'b'});
  with_tail.push_back(std::byte{'c'});
  auto const riff_size = static_cast<unsigned>(with_tail.size() - 8);
  for (unsigned i = 0; i < 4; ++i) with_tail[4 + i] = static_cast<std::byte>(riff_size >> (i * 8));
  auto d2 = Decoder::open(ByteSource::memory(with_tail));
  check(d2 && d2->info().frames == 4);
}
}  // namespace

auto main(int argc, char** argv) -> int {
  if (argc == 2 && std::string_view{argv[1]} == "--loading-bench") {
    using Clock   = chrono::steady_clock;
    auto const ms = [](Clock::time_point begin) {
      return chrono::duration<double, std::milli>{Clock::now() - begin}.count();
    };

    AudioSystem                 audio{audio_output_mode::auto_xaudio2, {}, true};
    std::vector<byte_buffer>    clips;
    std::array<VoiceHandle, 46> handles{};
    for (unsigned i{}; i < handles.size(); ++i) clips.push_back(wave(1, 16, byte_buffer((64 + i * 4) * 1024), 48000));
    auto const start{Clock::now()};
    for (std::size_t i{}; i < handles.size(); ++i)
      handles[i] = audio.create_voice(ByteSource::memory(clips[i])).value();
    auto const created{ms(start)};
    auto const play{Clock::now()};
    check(audio.play(handles.front()).has_value());
    auto const first{ms(play)};
    for (auto h: handles) check(audio.seek(h, 0).has_value());
    std::println("audio create={} first={} decoded={}", created, first, audio.output_status().static_decodes);
    check(audio.output_status().static_decodes == handles.size());
    for (auto h: handles) check(audio.destroy_voice(h).has_value());
    audio.quiesce();
    return 0;
  }
  {
    AudioSystem  engine{audio_output_mode::auto_xaudio2, {}, true};
    auto const   bytes = wave(1, 16, byte_buffer(192 * 1024), 48000);
    auto const   h     = engine.create_voice(ByteSource::memory(bytes)).value();
    std::jthread play{[&] {
      auto const ok = engine.play(h);
      check(ok || ok.error() == error::invalid_handle);
    }};
    check(engine.destroy_voice(h).has_value());
    auto const next = engine.create_voice(ByteSource::memory(bytes)).value();
    check(!engine.seek(h, 0) && engine.seek(next, 0));
    if (engine.output_mode() == audio_output_mode::auto_xaudio2) check(engine.resident(next) != nullptr);
    engine.clear();
    check(!engine.play(next));
    for (int i{}; i < 8; ++i) check(engine.create_voice(ByteSource::memory(bytes)).has_value());
    engine.quiesce();
  }
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() > 1) {
    vfs::FileSystem mounts;
    for (std::size_t i{1}; i < options.size(); ++i) {
      if (options[i].ends_with(".dat")) {
        auto path    = engine::io::utf8_path(fs::path(options[i]).native());
        auto entries = vfs::index_archive(path);
        check(entries && mounts.mount(path).value_or(false));
        std::print("{},mounted,{:d}\n", options[i], entries->size());
        for (auto const& entry: *entries) {
          if (!entry.name.ends_with(".ogg") && !entry.name.ends_with(".wav") && !entry.name.ends_with(".mp3")) continue;
          auto input = entry.open();
          check(input.has_value());
          auto track = Decoder::open(std::move(*input));
          check(track.has_value());
          std::vector<float> chunk(4096 * track->info().channels);
          std::size_t        frames{};
          for (;;) {
            auto n = track->read(chunk);
            check(n.has_value());
            if (!*n) break;
            frames += *n;
          }
          check(frames > 0);
          auto const& name = entry.name;
          std::print("{},{},{:d}\n", options[i], reinterpret_cast<char const*>(name.c_str()), frames);
        }
        continue;
      }
      auto bytes  = tone(options[i]);
      auto stream = Decoder::open(ByteSource::memory(bytes), false);
      check(stream.has_value());
      auto               info = stream->info();
      std::vector<float> block(info.sample_rate * info.channels);
      std::size_t        total{}, active{}, last{};
      for (;;) {
        auto count = stream->read(block);
        check(count.has_value());
        if (!*count) break;
        auto peak =
          ranges::max(std::span(block).first(*count * info.channels), {}, [](float x) { return std::abs(x); });
        total += *count;
        if (std::abs(peak) > 1e-6F) {
          ++active;
          last = total;
        }
      }
      check(total > 0 && (info.frames <= info.sample_rate * 2ULL || last > info.sample_rate * 2ULL));
      auto local = Decoder::open(ByteSource::memory(bytes));
      check(local && local->read(block).value_or(0) > 0);
      auto near_end = info.frames > 16 ? info.frames - 16 : 0;
      check(stream->seek(near_end) && stream->tell() == near_end);
      check(stream->read(block, {0, info.frames}) == info.sample_rate);
      std::print(
        "{},{:d},{:d},{:d},{:d},{:d},{:d},ok,ok\n",
        options[i],
        info.sample_rate,
        info.frames,
        total,
        local->info().frames,
        active,
        last
      );
    }
    return 0;
  }
  tempo_probe();
  granule_regression(tone("onset.ogg"));
  peak_limiter();
  for (auto format: {codec::wav, codec::ogg, codec::mp3})
    for (bool small: {true, false}) {
      PlayParams p{.loop_enable = true, .loop_start = 1, .loop_end = 2};
      StreamInfo stream{format, 48000, 2, small ? 96000u : 96001u};
      p.retrigger_if_playing = stream.uses_static_buffer((1u << 20u) - static_cast<unsigned>(small));
      if (format != codec::wav) check(stream.uses_static_buffer(1u << 22u) == small);
      else check(stream.uses_static_buffer(42u));
      apply_sound_info(p, 3, 4);
      bool const local = small;
      check(p.retrigger_if_playing == local && p.loop_start == (local ? 1 : 3) && p.loop_end == (local ? 2 : 4));
    }
  check(keep_player(true, false, false) && keep_player(true, true, true));
  check(!keep_player(false, false, true) && !keep_player(true, true, false));
  std::println("Woo retrigger, SoundInfo and cached-player lifetime passed");
  check(StreamInfo{}.duration() == 0.0);
  byte_buffer pcm(16000);
  for (std::size_t i = 1; i < pcm.size(); i += 2) pcm[i] = static_cast<std::byte>(i);
  auto const wav = wave(1, 16, pcm);
  short_reads(wav);
  auto               streamed = Decoder::open(ByteSource::memory(wav), false);
  auto               cached   = Decoder::open(ByteSource::memory(wav));
  std::vector<float> a(8000), b(8000);
  check(streamed && cached && streamed->read(a) == 8000 && cached->read(b) == 8000 && a == b);
  for (auto mode: {audio_output_mode::silent_virtual_clock, audio_output_mode::offline_pcm}) {
    AudioSystem audio(mode);
    auto const  h = audio.create_voice(ByteSource::memory(wav)).value();
    check(!audio.suspended() && audio.play(h) && audio.set_fade(h, -20) && audio.advance(0.25));
    audio.set_suspended(true);
    audio.set_suspended(true);
    check(audio.suspended() && audio.advance(60) && audio.advance(600));
    if (mode == audio_output_mode::offline_pcm) {
      std::array<float, 128> silence{};
      silence.fill(1);
      check(audio.render_offline(h, silence) == 0 && ranges::all_of(silence, [](float x) { return x == 0; }));
    }
    check(audio.voice_snapshot(h)->position == 0.25 && audio.volume(h) == 95 && audio.fade_rate(h) == -20);
    audio.set_suspended(false);
    check(
      !audio.suspended() && audio.advance(0.25) && audio.voice_snapshot(h)->position == 0.5 && audio.volume(h) == 90
    );
  }
  clock_test(wav);
  for (unsigned bits: {8, 16, 24, 32}) {
    auto const  width = bits / 8;
    byte_buffer data(width * 3);
    data[width - 1]         = static_cast<std::byte>(bits == 8 ? 0 : 128);
    data[2 * width - 1]     = static_cast<std::byte>(bits == 8 ? 128 : 0);
    data[3 * width - 1]     = static_cast<std::byte>(bits == 8 ? 192 : 64);
    auto               file = wave(1, bits, data);
    auto               d    = Decoder::open(ByteSource::memory(file));
    std::vector<float> out(3);
    check(d && d->read(out) == 3 && out[0] == -1 && out[1] == 0 && out[2] == 0.5F);
    if (data.size() % 2) {
      file.pop_back();  // Missing final alignment byte, all samples intact.
      check(Decoder::open(ByteSource::memory(file)).has_value());
    }
    file.pop_back();
    check(!Decoder::open(ByteSource::memory(file)));
  }
  decode(wav, codec::wav);
  std::vector<float> f(8000);
  for (std::size_t i = 0; i < f.size(); ++i) f[i] = std::sin(static_cast<float>(i) * 0.001F);
  auto const raw = std::as_bytes(std::span(f));
  decode(wave(3, 32, {raw.begin(), raw.end()}), codec::wav);
  auto const         extended = wave(0xfffe, 32, {raw.begin(), raw.end()});
  auto               d        = Decoder::open(ByteSource::memory(extended));
  std::vector<float> out(f.size());
  check(d && d->read(out) == f.size() && out == f);
  for (auto name: {"media/short.opus", "media/short.flac"}) {
    auto file             = tone(name);
    auto resident_decoder = Decoder::open(ByteSource::memory(file));
    auto stream           = Decoder::open(ByteSource::memory(file), false);
    check(resident_decoder && stream && resident_decoder->resident() && !stream->resident());
    check(stream->info().frames == 4800 && stream->info().sample_rate == 48000);
    std::array<float, 480> expected{}, actual{};
    check(resident_decoder->seek(400) && stream->seek(400));
    check(resident_decoder->read(expected, {300, 500}) == 480 && stream->read(actual, {300, 500}) == 480);
    for (auto i = 0uz; i < actual.size(); ++i) check(std::abs(expected[i] - actual[i]) < 0.001f);
    file.resize(16);
    check(!Decoder::open(ByteSource::memory(file)));
  }
  auto const ogg = tone("tone.ogg");
  decode(ogg, codec::ogg);
  short_reads(ogg);
  auto const short_wav = probe_wave(false), long_wav = probe_wave(true);
  auto const short_ogg = tone("onset.ogg"), long_ogg = tone("sustain.ogg");
  check(long_wav.size() == (1u << 20u));
  // Each fixture owns its own muted device. Exercise offline decoding during the playback waits.
  std::jthread ogg_playback([&] { hardware(short_ogg); });
  std::jthread wav_playback([&] { hardware(short_wav); });
  std::jthread transport_stress([&] { stress(ogg); });
  device_tempo(short_wav);
  for (double speed: {.25, 4.}) {
    AudioSystem audio{audio_output_mode::offline_pcm, {}, false, 0, speed};
    for (auto bytes: {&short_ogg, &long_ogg}) {
      auto                   h = audio.create_voice(ByteSource::memory(*bytes)).value();
      std::array<float, 512> original{}, restarted{};
      check(audio.play(h) && audio.render_offline(h, original).value() > 0);
      check(ranges::any_of(original, [](float x) { return std::abs(x) > .1f; }));
      check(audio.stop(h) && audio.play(h) && audio.render_offline(h, restarted).value() > 0 && original == restarted);
    }
  }
  onsets(short_wav, true);
  shared_se(short_ogg);
  onsets(short_ogg, true);
  onsets(long_ogg, false);
  onsets(long_wav, false);
  controls(wav);
  auto const mp3 = tone("tone.mp3");
  decode(mp3, codec::mp3);
  auto const packed = tone("packed.wav");
  decode(packed, codec::mp3);
  spectrum_cases();
  {
    AudioSystem audio{audio_output_mode::offline_pcm};
    StaticPcm   resident;
    check(!audio.create_voice(ByteSource::memory(mp3), nullptr, false));
    check(!audio.create_voice(ByteSource::memory(extended), nullptr, false));
    check(audio.create_voice(ByteSource::memory(packed), &resident, false).has_value() && resident);
    check(audio.create_voice(ByteSource{}, &resident, false).has_value());
    StreamInfo info{
      .codec = codec::wav, .sample_rate = 48000, .channels = 2, .frames = 200000, .wave_bytes = (1u << 20u) - 4u
    };
    check(info.supported_by_sx() && info.retrigger(1u << 20u, true) && !info.retrigger(1u << 20u, false));
    info.wave_bytes += 4;
    check(!info.retrigger(1u << 20u, true));
    info.wave_extensible = true;
    check(!info.supported_by_sx());
  }
  auto const marker  = std::as_bytes(std::span("data", 4));
  auto const payload = ranges::search(packed, marker);
  check(!payload.empty() && packed.end() - payload.end() > 4);
  byte_buffer short_mp3(payload.end() + 4, packed.end());
  short_reads(packed);
  short_reads(short_mp3);
  for (auto const* sample: {&short_wav, &short_ogg, &packed}) sound_info(*sample, true);
  sound_info(short_mp3, true);
  for (auto const* sample: {&long_wav, &long_ogg, &mp3}) sound_info(*sample, false);
  sound_info(wave(85, 16, mp3), false);
  std::println("SoundInfo loops and restart policy passed: static + stream WAV, Ogg, MP3 and RIFF 85");
  ogg_playback.join();
  wav_playback.join();
  transport_stress.join();
  invalid_rate_isolation(short_wav);
  crafted_ogg_static_buffer_cap(short_ogg);
  shared_sound_binding();
  static_pcm_cache();
  isolated_voice_and_fade(wav);
  subsample_loop_and_resume(wav);
  midi_rejection();
  odd_sized_final_wav_chunk();
  std::println("PASS: clock, short reads, PCM8/16/24/32, float/extensible, Vorbis, VBR MP3, RIFF 85, seek and loop");
}
