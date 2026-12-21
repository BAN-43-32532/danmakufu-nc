export module dnc.engine.stg.replay;
import std;

export namespace engine::stg {
struct ReplayDate {
  std::uint16_t      year{}, month{}, weekday{}, day{}, hour{}, minute{}, second{}, millisecond{};
  [[nodiscard]] auto format() const -> std::wstring;
};

struct ReplayKey {
  int id{}, frame{}, state{};
};

using ReplayBytes  = std::vector<std::byte>;
using ReplayValues = std::map<std::string, ReplayBytes>;

struct StageReplayData {
  std::wstring player_id{};
  std::wstring player_file{};
  std::wstring player_replay_name{};
  std::wstring main_id{};
  std::wstring main_name{};
  std::wstring main_path{};
  std::int64_t start_score{};
  std::int64_t last_score{};
  std::int64_t graze{};
  std::int64_t point{};
  int          end_frame{};
  int          rand_seed{};
  double       player_life{};
  double       player_bombs{};
  double       player_power{};
  int          rebirth_frame{};

  std::vector<float>                  fps;
  std::vector<ReplayKey>              key_record;
  std::map<std::string, ReplayValues> common_data;
  [[nodiscard]] auto                  average_fps() const noexcept -> double;
  [[nodiscard]] auto                  fps_at(int frame) const noexcept -> float;
};

struct ReplayHeader {
  std::wstring player_id{};
  std::wstring player_file{};
  std::wstring player_replay_name{};
  std::wstring comment{};
  std::wstring user_name{};
  std::int64_t total_score{};
  double       average_fps{};
  ReplayDate   date{};

  std::wstring path;
};

struct ReplayData: ReplayHeader {
  ReplayValues                   user_data;
  std::map<int, StageReplayData> stages;
};

[[nodiscard]] auto encode_replay(ReplayData const& data) -> std::optional<ReplayBytes>;
[[nodiscard]] auto decode_replay(std::span<std::byte const> bytes) -> std::optional<ReplayData>;
[[nodiscard]] auto load_replay(std::wstring const& path) -> std::optional<ReplayData>;
[[nodiscard]] auto
save_replay(std::wstring const& path, ReplayData const& data, bool (*validate)(std::wstring const&) = nullptr) -> bool;

struct ReplayCatalog {
  static constexpr int active = 0, first = 1, last = 99, user = 100;
  std::wstring         directory, prefix;
  explicit ReplayCatalog(std::wstring_view script);
  [[nodiscard]] auto path(int slot) const -> std::wstring;
  [[nodiscard]] auto scan() const -> std::map<int, ReplayData>;
};
}  // namespace engine::stg
