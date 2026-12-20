module;
#include <cerrno>
#include <climits>
#include <cstdint>
#include <dr_mp3.h>
#include <vorbis/vorbisfile.h>

module dnc.engine.audio;
import std;

namespace engine::audio {
// Callbacks see only the payload, including for an MP3 inside a RIFF data chunk.
struct Input {
  ByteSource    source;
  std::uint64_t offset{};
  std::uint64_t length{source.size()};
  bool          failed{};

  auto tell() const -> std::uint64_t { return source.tell() - offset; }

  auto seek(std::uint64_t pos) -> bool { return pos <= length && source.seek(offset + pos); }

  struct Offset {
    std::int64_t delta;
    int          origin;
  };

  auto relative(Offset offset_from) -> bool {
    auto const [delta, origin] = offset_from;
    if (origin != SEEK_SET && origin != SEEK_CUR && origin != SEEK_END) return false;
    auto const base = origin == SEEK_CUR ? tell() : origin == SEEK_END ? length : 0;
    if (delta < 0) {
      auto const back = 0 - static_cast<std::uint64_t>(delta);
      return back <= base && seek(base - back);
    }
    auto const forward = static_cast<std::uint64_t>(delta);
    return forward <= length - base && seek(base + forward);
  }

  auto read(std::span<std::byte> bytes) -> std::size_t {
    if (failed) return 0;
    auto const n = std::min(bytes.size(), length - tell());
    if (source.read(bytes.first(n)) != n) {
      failed = true;
      return 0;
    }
    return n;
  }

  template<class value_type>
  auto fetch(value_type& field) -> bool {
    return read(std::as_writable_bytes(std::span{&field, 1})) == sizeof(value_type);
  }
};

struct WavDecoder {
  std::uint16_t format{}, channels{};
  std::uint32_t rate{}, bytes_per_second{};
  std::uint16_t alignment{}, bits{};

  auto seek(Input& input, std::uint64_t frame) const -> bool { return input.seek(frame * alignment); }

  auto read(Input& input, std::span<float> out, std::size_t frames) const -> std::size_t {
    auto const width = static_cast<unsigned>(bits / 8);
    // Expand backward in the caller's buffer so unread narrow samples survive.
    auto       bytes = std::as_writable_bytes(out).first(frames * alignment);
    auto const count = input.read(bytes) / alignment;
    if (format == 3) return count;
    if (bits == 16) {
      for (auto i = count * channels; i != 0;) {
        --i;
        std::int16_t sample{};
        std::memcpy(&sample, bytes.data() + i * sizeof(sample), sizeof(sample));
        out[i] = static_cast<float>(sample) / 32768.F;
      }
      return count;
    }
    for (auto i = count * channels; i != 0;) {
      --i;
      auto const sample = bytes.subspan(i * width, width);
      if (bits == 8) {
        out[i] = static_cast<float>(std::to_integer<int>(sample[0]) - 128) / 128.0F;
      } else {
        std::uint32_t raw{};
        std::memcpy(&raw, sample.data(), width);
        auto const value = std::bit_cast<std::int32_t>(raw << (32U - bits));
        out[i]           = static_cast<float>(value) / 2147483648.0F;
      }
    }
    return count;
  }
};

static_assert(std::endian::native == std::endian::little && sizeof(WavDecoder) == 16);

struct Mp3Decoder {
  drmp3                         state{};
  std::vector<drmp3_seek_point> points;
  std::uint64_t                 total{};
  bool                          ready{};

  ~Mp3Decoder() {
    if (ready) drmp3_uninit(&state);
  }

  static auto read_bytes(void* p, void* dest, std::size_t n) -> std::size_t {
    return static_cast<Input*>(p)->read({static_cast<std::byte*>(dest), n});
  }

  auto open(Input& input) -> StreamInfo {
    auto const reposition = [](void* p, int delta, drmp3_seek_origin origin) -> drmp3_bool32 {
      int const base = origin == DRMP3_SEEK_CUR ? SEEK_CUR : origin == DRMP3_SEEK_END ? SEEK_END : SEEK_SET;
      return static_cast<Input*>(p)->relative({delta, base});
    };
    auto const position = [](void* p, drmp3_int64* cursor) -> drmp3_bool32 {
      *cursor = static_cast<drmp3_int64>(static_cast<Input*>(p)->tell());
      return DRMP3_TRUE;
    };
    ready = drmp3_init(&state, read_bytes, reposition, position, nullptr, &input, nullptr) != 0;
    if (!ready) return {};
    total = drmp3_get_pcm_frame_count(&state);
    if (!total || total == DRMP3_UINT64_MAX) return {};
    return {codec::mp3, state.sampleRate, state.channels, total};
  }

  auto seek(Input&, std::uint64_t frame) -> bool {
    // Index on the first long seek only. dr_mp3 restores the bit reservoir and synthesis history.
    if (frame >= state.sampleRate && points.empty()) {
      auto count = static_cast<drmp3_uint32>(std::min<std::uint64_t>(total / state.sampleRate, 4096));
      if (count > 0) {
        points.resize(count);
        if (!drmp3_calculate_seek_points(&state, &count, points.data()) || count == 0) {
          points.clear();
          return false;
        }
        points.resize(count);
        if (!drmp3_bind_seek_table(&state, count, points.data())) {
          points.clear();
          return false;
        }
      }
    }
    if (!drmp3_seek_to_pcm_frame(&state, frame)) return false;
    return frame == 0 || state.currentPCMFrame == frame + state.delayInPCMFrames;
  }

  auto read(Input&, std::span<float> out, std::size_t frames) -> std::size_t {
    return drmp3_read_pcm_frames_f32(&state, frames, out.data());
  }
};

struct OggDecoder {
  OggVorbis_File state{};
  bool           ready{};
  bool           hole_resync{};

  ~OggDecoder() {
    if (ready) ov_clear(&state);
  }

  static auto read_bytes(void* dest, std::size_t width, std::size_t n, void* p) -> std::size_t {
    auto& input = *static_cast<Input*>(p);
    if (!width || !n) return 0;
    auto const items = std::min(n, (input.length - input.tell()) / width);
    auto const read  = input.read({static_cast<std::byte*>(dest), width * items});
    if (input.failed) errno = EIO;
    return read / width;
  }

  static auto reposition(void* p, ogg_int64_t delta, int base) -> int {
    return static_cast<Input*>(p)->relative({delta, base}) ? 0 : -1;
  }

  auto open(Input& input) -> StreamInfo {
    ov_callbacks const callbacks{read_bytes, reposition, nullptr, [](void* p) {
      return static_cast<long>(static_cast<Input*>(p)->tell());
    }};
    ready = ov_open_callbacks(&input, &state, nullptr, 0, callbacks) == 0;
    if (!ready) return {};
    auto const* info   = ov_info(&state, 0);
    auto const  frames = ov_pcm_total(&state, -1);
    if (
      !info
      || info->channels <= 0
      || info->channels > static_cast<int>(max_decoder_channels)
      || info->rate <= 0
      || info->rate > static_cast<long>(max_decoder_sample_rate)
      || frames <= 0
    )
      return {};
    for (int i = 1; i < ov_streams(&state); ++i) {
      auto const* next = ov_info(&state, i);
      if (!next || next->channels != info->channels || next->rate != info->rate) return {};
    }
    return {
      codec::ogg,
      static_cast<std::uint32_t>(info->rate),
      static_cast<std::uint32_t>(info->channels),
      static_cast<std::uint64_t>(frames)
    };
  }

  auto seek(Input&, std::uint64_t frame) -> bool {
    auto const target = static_cast<ogg_int64_t>(frame);
    if (ov_pcm_seek(&state, target) != 0 || ov_pcm_tell(&state) != target) return false;
    hole_resync = false;
    return true;
  }

  auto read(Input&, std::span<float> out, std::size_t frames) -> std::size_t {
    float**     planar{};
    ogg_int64_t position  = ov_pcm_tell(&state);
    auto const  requested = static_cast<int>(std::min<std::size_t>(frames, std::numeric_limits<int>::max()));
    // Same retry budget as dnh-woo/platform/audio_vorbis_retry.hpp.
    long        n{};
    bool        saw_hole{};
    for (int attempt = 0; attempt < 4; ++attempt) {
      position = ov_pcm_tell(&state);
      n        = ov_read_float(&state, &planar, requested, nullptr);
      if (n != OV_HOLE) break;
      saw_hole    = true;
      hole_resync = true;
    }
    auto const after = ov_pcm_tell(&state);
    if (n <= 0 || after < 0) return 0;
    if (saw_hole || hole_resync) {
      // After OV_HOLE, vorbisfile may resync pcm_offset forward to the next page's granulepos.
      if (after < position + n) return 0;
      if (after > position + n) hole_resync = false;
    } else if (after != position + n) {
      return 0;
    }
    auto const channels = out.size() / frames;
    for (std::size_t c = 0; c < channels; ++c)
      for (long i = 0; i < n; ++i) out[static_cast<std::size_t>(i) * channels + c] = planar[c][i];
    return static_cast<std::size_t>(n);
  }
};

struct Decoder::Impl {
  Input                       input;
  WavDecoder                  wav{};
  std::vector<float>          resident{};
  std::unique_ptr<OggDecoder> ogg{};
  std::unique_ptr<Mp3Decoder> mp3{};

  auto dispatch(auto action) {
    if (ogg) return action(*ogg);
    if (mp3) return action(*mp3);
    return action(wav);
  }

  StreamInfo    info{};
  std::uint64_t cursor{};

  // RIFF bounds, padding and extensible subtypes follow dnh-woo/platform/audio_wave.cpp.
  auto wave() -> status {
    std::uint32_t size{}, tag{};
    if (!input.fetch(size) || !input.fetch(tag) || tag != 0x45564157 || size < 4 || size > input.length - 8)
      return std::unexpected(error::invalid_stream);  // WAVE
    input.length = 8ULL + size;
    std::uint64_t payload{}, bytes{};
    while (input.tell() < input.length) {
      if (!input.fetch(tag) || !input.fetch(size)) return std::unexpected(error::invalid_stream);
      auto const start  = input.tell();
      auto const padded = static_cast<std::uint64_t>(size) + (size & 1U);
      if (size > input.length - start) return std::unexpected(error::invalid_stream);
      auto const skip = std::min<std::uint64_t>(padded, input.length - start);
      if (tag == 0x20746d66) {  // fmt
        if (size < sizeof(wav) || !input.fetch(wav)) return std::unexpected(error::invalid_stream);
        if (wav.format == 0xfffe) {
          struct Extension {
            std::uint16_t length, valid_bits;
            std::uint32_t mask, subtype, guid_a, guid_b, guid_c;
          } ext{};

          if (
            size < 40
            || !input.fetch(ext)
            || ext.length < 22
            || ext.length > size - 18
            || ext.valid_bits > wav.bits
            || ext.subtype > UINT16_MAX
            || ext.guid_a != 0x00100000
            || ext.guid_b != 0xaa000080
            || ext.guid_c != 0x719b3800
          )
            return std::unexpected(error::invalid_stream);
          wav.format = static_cast<std::uint16_t>(ext.subtype);
        }
      } else if (tag == 0x61746164) {  // data
        payload = start;
        bytes   = size;
      }
      if (!input.seek(start + skip)) return std::unexpected(error::seek_failed);
    }
    if (!bytes || !wav.format) return std::unexpected(error::invalid_stream);
    if (!input.seek(payload)) return std::unexpected(error::seek_failed);
    input.offset = payload;
    input.length = bytes;
    if (wav.format == 0x0055) {
      info = (mp3 = std::make_unique<Mp3Decoder>())->open(input);
      return {};
    }
    bool const pcm = wav.format == 1 && (wav.bits == 8 || wav.bits == 16 || wav.bits == 24 || wav.bits == 32);
    if (!pcm && !(wav.format == 3 && wav.bits == 32)) return std::unexpected(error::unsupported_format);
    if (
      !wav.channels
      || wav.channels > max_decoder_channels
      || !wav.rate
      || wav.rate > max_decoder_sample_rate
      || wav.alignment != wav.channels * (wav.bits / 8)
      || bytes % wav.alignment
    )
      return std::unexpected(error::invalid_stream);
    info = {codec::wav, wav.rate, wav.channels, bytes / wav.alignment};
    return {};
  }

  auto open() -> status {
    std::uint32_t tag{};
    if (!input.seek(0) || !input.fetch(tag)) return std::unexpected(error::invalid_stream);
    if (tag == 0x46464952) return wave();                                      // RIFF
    if (tag == 0x6468544d) return std::unexpected(error::unsupported_format);  // MThd
    if (!input.seek(0)) return std::unexpected(error::seek_failed);
    if (tag == 0x5367674f) {  // OggS
      // This vorbisfile ABI has a signed 32-bit tell callback on Windows.
      if (input.length > LONG_MAX) return std::unexpected(error::unsupported_format);
      info = (ogg = std::make_unique<OggDecoder>())->open(input);
    } else info = (mp3 = std::make_unique<Mp3Decoder>())->open(input);
    return {};
  }
};

Decoder::Decoder(ByteSource source): impl_(new Impl{Input{std::move(source)}}) {}

Decoder::Decoder(Decoder&&) noexcept                    = default;
auto Decoder::operator=(Decoder&&) noexcept -> Decoder& = default;
Decoder::~Decoder()                                     = default;

auto Decoder::open(ByteSource source, bool cache_static) -> result<Decoder> {
  Decoder    decoder(std::move(source));
  auto const result = decoder.impl_->open();
  if (decoder.impl_->input.failed) return std::unexpected(error::read_failed);
  if (!result) return std::unexpected(result.error());
  auto const info = decoder.info();
  if (
    !info.frames
    || info.sample_rate == 0
    || info.sample_rate > max_decoder_sample_rate
    || info.channels == 0
    || info.channels > max_decoder_channels
  )
    return std::unexpected(error::invalid_stream);
  if (
    cache_static
    && info.uses_static_buffer(decoder.impl_->input.source.size())
    && info.decoded_bytes_within(max_static_buffer_bytes)
  ) {
    std::vector<float> samples(static_cast<std::size_t>(info.frames * info.channels));
    if (decoder.read(samples) != info.frames) return std::unexpected(error::read_failed);
    decoder.impl_->resident = std::move(samples);
    decoder.impl_->cursor   = 0;
    decoder.impl_->ogg.reset();
    decoder.impl_->mp3.reset();
    decoder.impl_->input.source = ByteSource{};
  }
  return decoder;
}

auto Decoder::info() const -> StreamInfo { return impl_->info; }

auto Decoder::tell() const -> std::uint64_t { return impl_->cursor; }

auto Decoder::seek(std::uint64_t frame) -> status {
  if (frame > info().frames) return std::unexpected(error::invalid_argument);
  if (impl_->resident.empty() && frame != info().frames && !impl_->dispatch([&](auto& decoder) {
    return decoder.seek(impl_->input, frame);
  }))
    return std::unexpected(error::seek_failed);
  if (impl_->input.failed) return std::unexpected(error::read_failed);
  impl_->cursor = frame;
  return {};
}

auto Decoder::read(std::span<float> samples, Loop loop) -> result<std::size_t> {
  auto const channels = info().channels;
  auto const end      = loop.end ? loop.end : info().frames;
  if ((!loop.end && loop.begin) || samples.size() % channels || end > info().frames || (loop.end && loop.begin >= end))
    return std::unexpected(error::invalid_argument);
  std::size_t done{};
  while (!samples.empty()) {
    if (tell() >= end) {
      if (!loop.end) break;
      if (!seek(loop.begin)) return std::unexpected(error::seek_failed);
    }
    auto const frames = std::min(samples.size() / channels, end - tell());
    auto const n      = impl_->dispatch([&](auto& decoder) {
      if (!impl_->resident.empty()) {
        std::ranges::copy(std::span(impl_->resident).subspan(tell() * channels, frames * channels), samples.begin());
        return frames;
      }
      return decoder.read(impl_->input, samples.first(frames * channels), frames);
    });
    if (impl_->input.failed) return std::unexpected(error::read_failed);
    if (!n) break;
    done          += n;
    impl_->cursor += n;
    samples        = samples.subspan(n * channels);
  }
  return done;
}
}  // namespace engine::audio
