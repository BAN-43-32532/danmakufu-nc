module dnc.engine.audio;
import std;
import dnc.vendor.codecs;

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
    if (origin != ov_seek_set && origin != ov_seek_cur && origin != ov_seek_end) return false;
    auto const base = origin == ov_seek_cur ? tell() : origin == ov_seek_end ? length : 0;
    if (delta < 0) {
      auto const back = 0 - static_cast<std::uint64_t>(delta);
      return back <= base && seek(base - back);
    }
    auto const forward = static_cast<std::uint64_t>(delta);
    return forward <= length - base && seek(base + forward);
  }

  auto read(std::span<std::byte> bytes) -> std::size_t {
    if (failed) return 0;
    auto const n =
      static_cast<std::size_t>(std::ranges::min(static_cast<std::uint64_t>(bytes.size()), length - tell()));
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
    if (format == 3) {
      for (auto& sample: out.first(count * channels))
        if (!std::isfinite(sample)) sample = 0;
      return count;
    }
    if (bits == 16) {
      for (auto i = count * channels; i != 0;) {
        --i;
        std::int16_t sample{};
        std::ranges::copy(
          bytes.subspan(i * sizeof(sample), sizeof(sample)), std::as_writable_bytes(std::span(&sample, 1)).begin()
        );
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
        std::ranges::copy(sample, std::as_writable_bytes(std::span(&raw, 1)).begin());
        auto const value = std::bit_cast<std::int32_t>(raw << (32U - bits));
        out[i]           = static_cast<float>(value) / 2147483648.0F;
      }
    }
    return count;
  }
};

static_assert(
  std::endian::native == std::endian::little
  && std::is_standard_layout_v<WavDecoder>
  && sizeof(WavDecoder) == 16
  && alignof(WavDecoder) == 4
);

struct Mp3Decoder {
  drmp3                         state{};
  std::vector<drmp3_seek_point> points;
  std::uint64_t                 total{};
  bool                          ready{};

  Mp3Decoder()                                     = default;
  Mp3Decoder(Mp3Decoder const&)                    = delete;
  Mp3Decoder(Mp3Decoder&&)                         = delete;
  auto operator=(Mp3Decoder const&) -> Mp3Decoder& = delete;
  auto operator=(Mp3Decoder&&) -> Mp3Decoder&      = delete;

  ~Mp3Decoder() {
    if (ready) drmp3_uninit(&state);
  }

  static auto read_bytes(void* p, void* dest, std::size_t n) -> std::size_t {
    return static_cast<Input*>(p)->read({static_cast<std::byte*>(dest), n});
  }

  auto open(Input& input) -> StreamInfo {
    auto const reposition = [](void* p, int delta, drmp3_seek_origin origin) -> drmp3_bool32 {
      int const base = origin == DRMP3_SEEK_CUR ? ov_seek_cur : origin == DRMP3_SEEK_END ? ov_seek_end : ov_seek_set;
      return static_cast<Input*>(p)->relative({delta, base});
    };
    auto const position = [](void* p, drmp3_int64* cursor) -> drmp3_bool32 {
      *cursor = static_cast<drmp3_int64>(static_cast<Input*>(p)->tell());
      return drmp3_true;
    };
    ready = drmp3_init(&state, read_bytes, reposition, position, nullptr, &input, nullptr) != 0;
    if (!ready) return {};
    total = drmp3_get_pcm_frame_count(&state);
    if (!total || total == drmp3_uint64_max) return {};
    return {codec::mp3, state.sampleRate, state.channels, total};
  }

  auto seek(Input&, std::uint64_t frame) -> bool {
    // Index on the first long seek only. dr_mp3 restores the bit reservoir and synthesis history.
    if (frame >= state.sampleRate && points.empty()) {
      auto count = static_cast<drmp3_uint32>(std::ranges::min(total / state.sampleRate, std::uint64_t{4096}));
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
    return static_cast<std::size_t>(drmp3_read_pcm_frames_f32(&state, frames, out.data()));
  }
};

struct FlacDecoder {
  std::unique_ptr<drflac, decltype(&drflac_close)> stream{nullptr, drflac_close};

  static auto bytes(void* context, void* data, std::size_t size) -> std::size_t {
    return static_cast<Input*>(context)->read({static_cast<std::byte*>(data), size});
  }

  static auto reposition(void* context, int offset, drflac_seek_origin origin) -> drflac_bool32 {
    return static_cast<Input*>(context)->relative(
      {offset,
       origin == DRFLAC_SEEK_CUR   ? ov_seek_cur
       : origin == DRFLAC_SEEK_END ? ov_seek_end
                                   : ov_seek_set}
    );
  }

  static auto position(void* context, drflac_int64* cursor) -> drflac_bool32 {
    auto const pos = static_cast<Input*>(context)->tell();
    if (!std::in_range<drflac_int64>(pos)) return 0;
    *cursor = static_cast<drflac_int64>(pos);
    return 1;
  }

  auto open(Input& input) -> StreamInfo {
    stream.reset(drflac_open(bytes, reposition, position, &input, nullptr));
    if (!stream) return {};
    return {
      .codec           = codec::flac,
      .sample_rate     = stream->sampleRate,
      .channels        = stream->channels,
      .frames          = stream->totalPCMFrameCount,
      .bits_per_sample = stream->bitsPerSample
    };
  }

  auto seek(Input&, std::uint64_t frame) -> bool { return drflac_seek_to_pcm_frame(stream.get(), frame) != 0; }

  auto read(Input&, std::span<float> out, std::size_t frames) -> result<std::size_t> {
    auto const n = drflac_read_pcm_frames_f32(stream.get(), frames, out.data());
    if (n != frames) return std::unexpected(error::invalid_stream);
    return static_cast<std::size_t>(n);
  }
};

// RFC 7845 mandates a complete identification packet on the first page.
[[nodiscard]] auto opus_page(Input& input) -> bool {
  constexpr auto                     page_header = 27uz;
  constexpr auto                     signature   = std::string_view{"OpusHead"};
  std::array<std::byte, page_header> page{};
  if (!input.fetch(page) || page[4] != std::byte{} || page[5] != std::byte{2}) return false;
  auto const                 segments = std::to_integer<unsigned>(page.back());
  std::array<std::byte, 255> lacing{};
  if (
    !segments
    || input.read(std::span{lacing}.first(segments)) != segments
    || std::to_integer<unsigned>(lacing.front()) < signature.size()
  )
    return false;
  std::array<char, signature.size()> head{};
  return input.fetch(head) && std::ranges::equal(head, signature);
}

struct OpusDecoder {
  std::unique_ptr<OggOpusFile, decltype(&op_free)> stream{nullptr, op_free};

  static auto bytes(void* context, unsigned char* data, int size) -> int {
    if (size < 0) return -1;
    auto&      input = *static_cast<Input*>(context);
    auto const n     = input.read({reinterpret_cast<std::byte*>(data), static_cast<std::size_t>(size)});
    return input.failed ? -1 : static_cast<int>(n);
  }

  static auto reposition(void* context, opus_int64 delta, int base) -> int {
    return static_cast<Input*>(context)->relative({delta, base}) ? 0 : -1;
  }

  static auto position(void* context) -> opus_int64 {
    return static_cast<opus_int64>(static_cast<Input*>(context)->tell());
  }

  auto open(Input& input) -> StreamInfo {
    // libopusfile presents the trimmed, gain-adjusted 48 kHz PCM timeline.
    constexpr auto rate = 48000u;
    if (!std::in_range<opus_int64>(input.length)) return {};
    OpusFileCallbacks const callbacks{bytes, reposition, position, nullptr};
    stream.reset(op_open_callbacks(&input, &callbacks, nullptr, 0, nullptr));
    if (!stream) return {};
    auto const  frames = op_pcm_total(stream.get(), -1);
    auto const* first  = op_head(stream.get(), 0);
    if (
      !first || first->channel_count <= 0 || std::cmp_greater(first->channel_count, max_decoder_channels) || frames <= 0
    )
      return {};
    for (int i = 1; i < op_link_count(stream.get()); ++i) {
      auto const* next = op_head(stream.get(), i);
      if (!next || next->channel_count != first->channel_count) return {};
    }
    return {
      .codec       = codec::opus,
      .sample_rate = rate,
      .channels    = static_cast<unsigned>(first->channel_count),
      .frames      = static_cast<std::uint64_t>(frames)
    };
  }

  auto seek(Input&, std::uint64_t frame) -> bool {
    auto const pos = static_cast<opus_int64>(frame);
    return op_pcm_seek(stream.get(), pos) == 0 && op_pcm_tell(stream.get()) == pos;
  }

  auto read(Input&, std::span<float> out, std::size_t frames) -> result<std::size_t> {
    auto const size = std::ranges::min(out.size(), static_cast<std::size_t>(std::numeric_limits<int>::max()));
    auto const n    = op_read_float(stream.get(), out.data(), static_cast<int>(size), nullptr);
    if (n <= 0 || std::cmp_greater(n, frames)) return std::unexpected(error::invalid_stream);
    return static_cast<std::size_t>(n);
  }
};

struct OggDecoder {
  OggVorbis_File state{};
  bool           ready{};
  OggDecoder()                                     = default;
  OggDecoder(OggDecoder const&)                    = delete;
  OggDecoder(OggDecoder&&)                         = delete;
  auto operator=(OggDecoder const&) -> OggDecoder& = delete;
  auto operator=(OggDecoder&&) -> OggDecoder&      = delete;

  ~OggDecoder() {
    if (ready) ov_clear(&state);
  }

  static auto read_bytes(void* dest, std::size_t width, std::size_t n, void* p) -> std::size_t {
    auto& input = *static_cast<Input*>(p);
    if (!width || !n) return 0;
    auto const items =
      static_cast<std::size_t>(std::ranges::min(static_cast<std::uint64_t>(n), (input.length - input.tell()) / width));
    auto const read = input.read({static_cast<std::byte*>(dest), width * items});
    if (input.failed) vorbis_read_error();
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
    return ov_pcm_seek(&state, target) == 0 && ov_pcm_tell(&state) >= 0;
  }

  auto read(Input& input, std::span<float> out, std::size_t frames) -> result<std::size_t> {
    if (!frames) return 0;
    auto const requested =
      static_cast<int>(std::ranges::min(frames, static_cast<std::size_t>(std::numeric_limits<int>::max())));
    float** planar{};
    long    n{};
    for (int retry = 0; retry <= 4; ++retry) {
      n = ov_read_float(&state, &planar, requested, nullptr);
      if (input.failed) return std::unexpected(error::read_failed);
      if (n != ov_hole) break;
    }
    if (!n) return 0;
    if (n < 0 || n > requested || !planar) return std::unexpected(error::invalid_stream);
    // Granule positions may jump between pages. The caller counts actual PCM frames.
    auto const channels = out.size() / frames;
    for (std::size_t c = 0; c < channels; ++c) {
      if (!planar[c]) return std::unexpected(error::invalid_stream);
      for (long i = 0; i < n; ++i) out[static_cast<std::size_t>(i) * channels + c] = planar[c][i];
    }
    return static_cast<std::size_t>(n);
  }
};

struct Decoder::Impl {
  Input                        input;
  WavDecoder                   wav{};
  StaticPcm                    resident{};
  std::unique_ptr<FlacDecoder> flac{};
  std::unique_ptr<OpusDecoder> opus{};
  std::unique_ptr<OggDecoder>  ogg{};
  std::unique_ptr<Mp3Decoder>  mp3{};

  auto dispatch(auto action) {
    if (flac) return action(*flac);
    if (opus) return action(*opus);
    if (ogg) return action(*ogg);
    if (mp3) return action(*mp3);
    return action(wav);
  }

  StreamInfo    info{};
  std::uint64_t cursor{};

  // RIFF bounds, padding and extensible subtypes follow dnh-woo/platform/audio_wave.cpp.
  auto wave() -> status {
    std::uint32_t size{}, tag{};
    if (!input.fetch(size) || !input.fetch(tag) || tag != 0x45564157 || size < 4)
      return std::unexpected(error::invalid_stream);  // WAVE
    input.length = std::ranges::min(input.length, static_cast<std::uint64_t>(8ULL + size));
    std::uint64_t payload{}, bytes{};
    bool          extensible{};
    while (input.tell() < input.length) {
      if (!input.fetch(tag) || !input.fetch(size)) return std::unexpected(error::invalid_stream);
      auto const start  = input.tell();
      auto const padded = static_cast<std::uint64_t>(size) + (size & 1U);
      if (size > input.length - start) return std::unexpected(error::invalid_stream);
      auto const skip = std::ranges::min(padded, input.length - start);
      if (tag == 0x20746d66) {  // fmt
        if (size < sizeof(wav) || !input.fetch(wav)) return std::unexpected(error::invalid_stream);
        if (wav.format == 0xfffe) {
          extensible = true;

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
            || ext.subtype > std::numeric_limits<std::uint16_t>::max()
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
      if (bytes && wav.format) break;
      if (!input.seek(start + skip)) return std::unexpected(error::seek_failed);
    }
    if (!bytes || !wav.format) return std::unexpected(error::invalid_stream);
    if (!input.seek(payload)) return std::unexpected(error::seek_failed);
    input.offset = payload;
    input.length = bytes;
    if (wav.format == 0x0055) {
      info                 = (mp3 = std::make_unique<Mp3Decoder>())->open(input);
      info.wave_bytes      = static_cast<std::uint32_t>(bytes);
      info.wave_extensible = extensible;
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
      || bytes < wav.alignment
    )
      return std::unexpected(error::invalid_stream);
    input.length = (bytes / wav.alignment) * wav.alignment;
    info         = {
      .codec           = codec::wav,
      .sample_rate     = wav.rate,
      .channels        = wav.channels,
      .frames          = bytes / wav.alignment,
      .bits_per_sample = wav.bits,
      .block_align     = wav.alignment,
      .wave_bytes      = static_cast<std::uint32_t>(bytes),
      .wave_extensible = extensible
    };
    return {};
  }

  auto open() -> status {
    std::uint32_t tag{};
    if (!input.seek(0) || !input.fetch(tag)) return std::unexpected(error::invalid_stream);
    if (tag == 0x46464952) return wave();                                      // RIFF
    if (tag == 0x6468544d) return std::unexpected(error::unsupported_format);  // MThd
    if (!input.seek(0)) return std::unexpected(error::seek_failed);
    constexpr auto flac_magic = 0x43614c66u;  // fLaC, little endian
    if (tag == flac_magic) info = (flac = std::make_unique<FlacDecoder>())->open(input);
    else if (tag == 0x5367674f) {  // OggS
      auto const is_opus = opus_page(input);
      if (!input.seek(0)) return std::unexpected(error::seek_failed);
      if (is_opus) {
        info = (opus = std::make_unique<OpusDecoder>())->open(input);
        return {};
      }
      // This vorbisfile ABI has a signed 32-bit tell callback on Windows.
      if (input.length > std::numeric_limits<long>::max()) return std::unexpected(error::unsupported_format);
      info = (ogg = std::make_unique<OggDecoder>())->open(input);
    } else info = (mp3 = std::make_unique<Mp3Decoder>())->open(input);
    return {};
  }
};

Decoder::Decoder(ByteSource source): impl_(std::make_unique<Impl>(Input{std::move(source)})) {}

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
  if (cache_static && info.uses_static_buffer(decoder.impl_->input.source.size())) {
    if (auto ok = decoder.make_resident(); !ok) return std::unexpected(ok.error());
  }
  return decoder;
}

auto Decoder::make_resident() -> status {
  auto const metadata = info();
  if (!metadata.uses_static_buffer(impl_->input.source.size())) return std::unexpected(error::invalid_argument);
  std::vector<float> samples(static_cast<std::size_t>(metadata.frames * metadata.channels));
  auto               got = read(samples);
  if (!got) return std::unexpected(got.error());
  if (!*got) return std::unexpected(error::invalid_stream);
  if (*got < metadata.frames) {
    samples.resize(*got * metadata.channels);
    impl_->info.frames = *got;
  }
  auto pcm        = std::make_unique<DecodedStaticPcm>();
  pcm->info_      = impl_->info;
  pcm->samples_   = std::move(samples);
  impl_->resident = std::move(pcm);
  impl_->cursor   = 0;
  impl_->flac.reset();
  impl_->opus.reset();
  impl_->ogg.reset();
  impl_->mp3.reset();
  impl_->input.source = ByteSource{};
  return {};
}

auto Decoder::from_static(StaticPcm const& pcm) -> result<Decoder> {
  if (!pcm || pcm->samples_.empty()) return std::unexpected(error::invalid_stream);
  Decoder decoder{ByteSource{}};
  decoder.impl_->info     = pcm->info_;
  decoder.impl_->resident = pcm;
  return decoder;
}

auto Decoder::resident() const -> StaticPcm { return impl_->resident; }

auto Decoder::info() const -> StreamInfo { return impl_->info; }

auto Decoder::tell() const -> std::uint64_t { return impl_->cursor; }

auto Decoder::seek(std::uint64_t frame) -> status {
  if (frame > info().frames) return std::unexpected(error::invalid_argument);
  if (!impl_->resident && frame != info().frames && !impl_->dispatch([&](auto& decoder) {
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
  bool        rewound{};
  while (!samples.empty()) {
    if (tell() >= end) {
      if (!loop.end) break;
      if (auto r = seek(loop.begin); !r) return std::unexpected(r.error());
      rewound = true;
    }
    auto const frames =
      static_cast<std::size_t>(std::ranges::min(static_cast<std::uint64_t>(samples.size() / channels), end - tell()));
    auto const got = impl_->dispatch([&](auto& decoder) -> result<std::size_t> {
      if (impl_->resident) {
        std::ranges::copy(
          std::span{impl_->resident->samples_}.subspan(static_cast<std::size_t>(tell() * channels), frames * channels),
          samples.begin()
        );
        return frames;
      }
      return decoder.read(impl_->input, samples.first(frames * channels), frames);
    });
    if (impl_->input.failed) return std::unexpected(error::read_failed);
    if (!got) return std::unexpected(got.error());
    auto n = *got;
    if (!n) {
      if (!loop.end) break;
      if (rewound) return std::unexpected(error::invalid_stream);
      if (auto r = seek(loop.begin); !r) return std::unexpected(r.error());
      rewound = true;
      continue;
    }
    if (n > frames) return std::unexpected(error::invalid_stream);
    rewound        = false;
    done          += n;
    impl_->cursor += n;
    samples        = samples.subspan(n * channels);
  }
  return done;
}
}  // namespace engine::audio
