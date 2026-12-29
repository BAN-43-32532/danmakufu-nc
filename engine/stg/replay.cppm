export module dnc.engine.stg.replay;
import std;
import dnc.engine.core.type;

export namespace engine::stg {
struct ReplayDate {
  std::uint16_t      year{}, month{}, weekday{}, day{}, hour{}, minute{}, second{}, millisecond{};
  [[nodiscard]] auto format() const -> std::string;
};

struct ReplayKey {
  int id{}, frame{}, state{};
};

// RecordBuffer reads character representations of the replay's binary fields.
[[nodiscard]] inline auto replay_chars(std::span<std::byte const> bytes) noexcept -> std::span<char const> {
  void const* address = bytes.data();
  return {static_cast<char const*>(address), bytes.size_bytes()};
}

using ReplayBytes  = std::vector<std::byte>;
using ReplayValues = std::map<std::string, ReplayBytes>;

struct StageReplayData {
  std::string   player_id{};
  std::string   player_file{};
  std::string   player_replay_name{};
  std::string   main_id{};
  std::string   main_name{};
  std::string   main_path{};
  std::int64_t  start_score{};
  std::int64_t  last_score{};
  std::int64_t  graze{};
  std::int64_t  point{};
  std::uint32_t end_frame{};
  std::uint32_t rand_seed{};
  double        player_life{};
  double        player_bombs{};
  double        player_power{};
  int           rebirth_frame{};

  std::vector<float>                  fps;
  std::vector<ReplayKey>              key_record;
  std::map<std::string, ReplayValues> common_data;
  [[nodiscard]] auto                  average_fps() const noexcept -> double;
  [[nodiscard]] auto                  fps_at(int frame) const noexcept -> float;
};

enum class ReplayFormat : std::uint8_t { classic, ph3sx, zlabel };

struct ReplayHeader {
  std::string  player_id{};
  std::string  player_file{};
  std::string  player_replay_name{};
  std::string  comment{};
  std::string  user_name{};
  std::int64_t total_score{};
  double       average_fps{};
  ReplayDate   date{};

  std::string   path;
  ReplayFormat  format{ReplayFormat::classic};
  std::uint64_t format_version{};
};

struct ReplayData: ReplayHeader {
  ReplayValues                   user_data;
  std::map<int, StageReplayData> stages;
};

[[nodiscard]] auto encode_replay(ReplayData const& data) -> result<ReplayBytes>;
[[nodiscard]] auto decode_replay(std::span<std::byte const> bytes) -> std::optional<ReplayData>;
[[nodiscard]] auto load_replay(std::string const& path) -> std::optional<ReplayData>;
[[nodiscard]] auto
save_replay(std::string const& path, ReplayData const& data, bool (*validate)(std::string const&) = nullptr) -> bool;

struct ReplayCatalog {
  static constexpr int active = 0, first = 1, last = 99, user = 100;
  std::string          directory, prefix;
  explicit ReplayCatalog(std::string_view script);
  [[nodiscard]] auto path(int slot) const -> std::string;
  [[nodiscard]] auto scan() const -> std::map<int, ReplayData>;
};
}  // namespace engine::stg
