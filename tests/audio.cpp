#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <source_location>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "../source/GcLib/Compatibility.hpp"
import dnh.engine.core;

namespace {
using namespace engine;
using namespace engine::audio;
using byte_buffer = std::vector<std::byte>;

auto check(bool condition, std::source_location loc = std::source_location::current()) -> void {
  if (!condition) {
    std::fprintf(stderr, "Failed at audio.cpp:%u\n", loc.line());
    std::exit(1);
  }
}

auto tone(char const* name) -> byte_buffer {
  std::ifstream in(std::filesystem::path(__FILE__).parent_path() / name, std::ios::binary | std::ios::ate);
  check(in.good());
  byte_buffer bytes(static_cast<std::size_t>(in.tellg()));
  in.seekg(0).read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  check(in.good());
  return bytes;
}

auto wave(unsigned format, unsigned bits, byte_buffer const& data) -> byte_buffer {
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
  put(8000);
  put(8000 * width);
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

auto decode(byte_buffer const& bytes, codec codec) -> void {
  auto d = Decoder::open(ByteSource::memory(bytes));
  check(d && d->info().codec == codec);
  auto const [kind, rate, channels, frames] = d->info();
  check(frames > 500 && (codec == codec::wav ? rate == 8000 && channels == 1 : rate == 44100 && channels == 2));
  std::vector<float> reference(frames * channels), block(127 * channels);
  for (std::size_t n = 0; n < frames;) {
    auto const count = d->read(block);
    check(count && *count == std::min<std::size_t>(127, frames - n));
    std::copy_n(block.begin(), *count * channels, reference.begin() + n * channels);
    n += *count;
  }
  check(d->read(block) == 0 && d->tell() == frames && !d->seek(frames + 1));
  check(std::ranges::any_of(reference, [](float x) { return std::abs(x) > 0.05F; }));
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
  struct Reader {
    ByteSource data;
    int        closed{};
  } reader{ByteSource::memory(bytes)};

  {
    auto       release = [&](Reader* r) { ++r->closed; };
    ByteSource source{
      bytes.size(),
      [r = std::unique_ptr<Reader, decltype(release)>(&reader, release)](
        std::uint64_t offset, std::span<std::byte> out
      ) -> std::size_t {
      if (out.empty()) return r->data.seek(offset);
      return r->data.read(out.first(std::min<std::size_t>(3, out.size())));
    }
    };
    auto d = Decoder::open(std::move(source));
    check(d && reader.closed == 1 && reader.data.tell() == bytes.size());
    std::vector<float> block(7);
    for (unsigned i = 0; i < 100; ++i) check(d->seek(i) && d->read(block) == 7 && reader.data.tell() == bytes.size());
  }
  check(reader.closed == 1);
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
  check(!a.advance(-1) && !a.seek(h, -1) && !a.play(h, {.loop_enable = true, .loop_start = 0.5, .loop_end = 0.25}));
  check(
    a.play(h, {0, true, 0.25, 1.0001, true})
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
  check(std::abs(a.voice_snapshot(h)->gain - std::pow(0.25, 1.66)) < 1e-10);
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

auto hardware(byte_buffer const& bytes) -> void {
  using namespace std::chrono_literals;
  AudioSystem a(audio_output_mode::auto_xaudio2);
  auto        h = a.create_voice(ByteSource::memory(bytes));
  check(h && a.set_volume(*h, 1) && a.set_pan(*h, -25) && a.play(*h, {.loop_enable = true}));
  for (int i = 0; i < 500 && a.voice_snapshot(*h)->position == 0; ++i) std::this_thread::sleep_for(10ms);
  auto status = a.output_status();
  std::printf(
    "output=%s HRESULT=0x%08X submitted=%llu played=%llu\n",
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
    check(a.set_volume(*h, 0).has_value());
    auto const count = a.voice_snapshot(*h)->stream.codec == codec::wav ? 80u : 6u;
    for (unsigned i = 0; i < count; ++i) {
      check(a.play(*h, {.start_time = 0.125, .loop_enable = true, .retrigger_if_playing = true}).has_value());
      std::this_thread::sleep_for(i % 2 ? 33ms : 17ms);
    }
    auto const current = a.output_status();
    std::printf(
      "%llu/%u retriggers started, %llu voices\n",
      current.source_starts - status.source_starts,
      count,
      current.source_voices_created
    );
    check(
      current.source_starts == status.source_starts + count && current.source_voices_created == 2 && !current.hresult
    );
  }
  check(a.stop(*h) && !a.is_playing(*h) && a.play(*h) && a.seek(*h, 0.125));
  std::this_thread::sleep_for(30ms);
  auto const stream = a.voice_snapshot(*h)->stream;
  auto const tail   = stream.duration() - 250.25 / stream.sample_rate;
  check(a.set_auto_delete(*h) && a.seek(*h, tail));
  for (int i = 0; i < 200 && a.is_playing(*h); ++i) std::this_thread::sleep_for(10ms);
  check(!a.voice_snapshot(*h));
  if (status.mode == audio_output_mode::auto_xaudio2) {
    for (int i = 0; i < 200 && a.output_status().source_voices_created != a.output_status().source_voices_destroyed;
         ++i)
      std::this_thread::sleep_for(2ms);
    auto const done = a.output_status();
    check(done.source_voices_created == done.source_voices_destroyed && !done.hresult);
    std::printf("released %llu/%llu voices\n", done.source_voices_destroyed, done.source_voices_created);
  }
  auto const active = a.create_voice(ByteSource::memory(bytes));
  check(active && a.set_volume(*active, 0) && a.play(*active, {.loop_enable = true}));
  std::this_thread::sleep_for(30ms);  // Shut down while a voice is still queued.
}
}  // namespace

auto main() -> int {
  for (auto format: {codec::wav, codec::ogg, codec::mp3})
    for (bool small: {true, false}) {
      PlayParams p{.loop_enable = true, .loop_start = 1, .loop_end = 2};
      p.retrigger_if_playing = woo::retrigger(small, format == codec::wav);
      woo::apply_sound_info(p, 3, 4);
      bool const local = small && format == codec::wav;
      check(p.retrigger_if_playing == local && p.loop_start == (local ? 1 : 3) && p.loop_end == (local ? 2 : 4));
    }
  check(woo::keep_player(true, false, false) && woo::keep_player(true, true, true));
  check(!woo::keep_player(false, false, true) && !woo::keep_player(true, true, false));
  std::puts("Woo retrigger, SoundInfo and cached-player lifetime passed");
  check(StreamInfo{}.duration() == 0.0);
  byte_buffer pcm(16000);
  for (std::size_t i = 1; i < pcm.size(); i += 2) pcm[i] = static_cast<std::byte>(i);
  auto const wav = wave(1, 16, pcm);
  short_reads(wav);
  auto               streamed = Decoder::open(ByteSource::memory(wav), false);
  auto               cached   = Decoder::open(ByteSource::memory(wav));
  std::vector<float> a(8000), b(8000);
  check(streamed && cached && streamed->read(a) == 8000 && cached->read(b) == 8000 && a == b);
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
  auto const ogg = tone("tone.ogg");
  decode(ogg, codec::ogg);
  hardware(ogg);
  hardware(wave(1, 16, byte_buffer(16000)));
  auto const mp3 = tone("tone.mp3");
  decode(mp3, codec::mp3);
  decode(tone("packed.wav"), codec::mp3);
  std::puts("PASS: clock, short reads, PCM8/16/24/32, float/extensible, Vorbis, VBR MP3, RIFF 85, seek and loop");
}
