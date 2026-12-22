export module dnc.engine.stg.library;
import std;
import dnc.engine.runtime.client;
import dnc.engine.stg.metadata;
import dnc.engine.core.utility;

export namespace engine::stg {
class Paths: public utility::PathProperty {
 public:
  [[nodiscard]] static std::wstring GetSystemResourceDirectory();
  [[nodiscard]] static std::wstring GetSystemImageDirectory();
  [[nodiscard]] static std::wstring GetSystemBgmDirectory();
  [[nodiscard]] static std::wstring GetSystemSeDirectory();

  [[nodiscard]] static std::wstring GetStgScriptRootDirectory();
  [[nodiscard]] static std::wstring GetStgDefaultScriptDirectory();
  [[nodiscard]] static std::wstring GetPlayerScriptRootDirectory();

  [[nodiscard]] static std::wstring GetReplaySaveDirectory(std::wstring const& scriptPath);
  [[nodiscard]] static std::wstring GetCommonDataPath(std::wstring const& scriptPath, std::wstring const& area);

  [[nodiscard]] static std::wstring ExtendRelativeToFull(std::wstring_view dir, std::wstring path);
};

class ScriptInformation {
  ScriptMetadata data_;
  using Info = std::shared_ptr<ScriptInformation>;
  using List = std::vector<Info>;
  static auto adapt(std::vector<ScriptMetadata> scripts) -> List;

 public:
  static constexpr int     TYPE_UNKNOWN = std::to_underlying(ScriptType::unknown);
  static constexpr int     TYPE_PLAYER  = std::to_underlying(ScriptType::player);
  static constexpr int     TYPE_SINGLE  = std::to_underlying(ScriptType::single);
  static constexpr int     TYPE_PLURAL  = std::to_underlying(ScriptType::plural);
  static constexpr int     TYPE_STAGE   = std::to_underlying(ScriptType::stage);
  static constexpr int     TYPE_PACKAGE = std::to_underlying(ScriptType::package);
  static constexpr int     MAX_ID       = 8;
  static constexpr wchar_t DEFAULT[]    = L"DEFAULT";

  explicit ScriptInformation(ScriptMetadata data): data_(std::move(data)) {}

  [[nodiscard]] int GetType() const noexcept { return std::to_underlying(data_.type); }

  [[nodiscard]] auto GetScriptPath() const noexcept -> std::wstring const& { return data_.path; }

  [[nodiscard]] auto GetArchivePath() const noexcept -> std::wstring const& { return data_.archive; }

  [[nodiscard]] auto GetID() const noexcept -> std::wstring const& { return data_.id; }

  [[nodiscard]] auto GetTitle() const noexcept -> std::wstring const& { return data_.title; }

  [[nodiscard]] auto GetText() const noexcept -> std::wstring const& { return data_.text; }

  [[nodiscard]] auto GetImagePath() const noexcept -> std::wstring const& { return data_.image; }

  [[nodiscard]] auto GetSystemPath() const noexcept -> std::wstring const& { return data_.system; }

  [[nodiscard]] auto GetBackgroundPath() const noexcept -> std::wstring const& { return data_.background; }

  [[nodiscard]] auto GetBgmPath() const noexcept -> std::wstring const& { return data_.bgm; }

  [[nodiscard]] auto GetReplayName() const noexcept -> std::wstring const& { return data_.replay_name; }

  [[nodiscard]] auto GetPlayerList() const noexcept -> std::vector<std::wstring> const& { return data_.players; }

  [[nodiscard]] static auto CreateScriptInformation(
    runtime::ClientServices const& host,
    std::wstring const&            path,
    bool                           need  = true,
    std::wstring*                  error = nullptr
  ) -> Info;
  [[nodiscard]] static auto CreateScriptInformation(
    std::wstring const& path,
    std::wstring_view   archive,
    std::string const&  bytes,
    bool                need  = true,
    std::wstring*       error = nullptr
  ) -> Info;
  [[nodiscard]] auto        CreatePlayerScriptInformationList(runtime::ClientServices const& host) const -> List;
  [[nodiscard]] static auto CreateScriptInformationList(std::wstring const& path, bool need = true) -> List;
  [[nodiscard]] static auto FindPlayerScriptInformationList(std::wstring const& root) -> List;
  static void               SortPlayerList(List& list);
  [[nodiscard]] static bool IsExcludeExtention(std::wstring_view extension);
};
}  // namespace engine::stg
