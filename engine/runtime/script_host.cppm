export module dnc.engine.runtime.script_host;
import std;
import dnc.engine.callback;
import dnc.engine.script;
import dnc.engine.script.dialect;
import dnc.engine.script.vm;
import dnc.engine.script.host;
import dnc.engine.script.client;
import dnc.engine.core.record;
import dnc.engine.world;
import dnc.engine.runtime.vfs_host;

export namespace engine::runtime {
[[nodiscard]] auto client_thread_id() noexcept -> unsigned long;
[[nodiscard]] auto local_datetime() -> std::wstring;
[[nodiscard]] auto script_listing(std::wstring const& dir, bool directories) -> std::vector<std::wstring>;

struct ScriptBuild {
  script::TypeRegistry&                   types;
  std::span<script::NativeFunction const> functions;
  script::VmRuntimeHooks                  hooks{};
  script::DialectProfile                  dialect{};
  std::uint64_t                           digest{};
  bool                                    manifest{};
  std::array<double, 16>*                 times{};
};

class ScriptUnit: public script::SourceStamp {
  struct Code final: script::CompiledScript {
    explicit Code(script::VmRuntimeHooks hooks): CompiledScript(hooks) {}
  };

  std::unique_ptr<Code> program_;
  std::wstring          path_;
  std::vector<char>     source_;

 public:
  std::shared_ptr<script::LineMap> lines = std::make_unique<script::LineMap>();

  [[nodiscard]] auto GetPath() const noexcept -> std::wstring const& { return path_; }

  void SetPath(std::wstring path) { path_ = std::move(path); }

  [[nodiscard]] auto GetSource() noexcept -> std::vector<char>& { return source_; }

  void SetSource(std::vector<char> source) { source_ = std::move(source); }

  [[nodiscard]] auto GetEngine() const noexcept -> script::CompiledScript* { return program_.get(); }

  [[nodiscard]] auto build(ScriptBuild request) -> bool;
};

using ScriptUnits = script::CompilationCache<std::shared_ptr<ScriptUnit>>;

class ScriptHost {
  VfsHost*     files_{};
  IncludeBatch batch_;
  std::wstring root_;

 public:
  explicit ScriptHost(VfsHost* files);
  [[nodiscard]] auto operator()(std::wstring const& path, std::optional<unsigned> size)
    -> std::expected<script::IncludeInput, script::ReadError>;
  [[nodiscard]] auto callbacks() & -> script::IncludeCallbacks;
  [[nodiscard]] auto
  verify(script::Compilation const& compilation, script::SourceStamp const& stamp, std::wstring const& path) -> bool;
  [[nodiscard]] auto expand(
    script::SourceStamp&           stamp,
    script::Compilation&           compilation,
    script::LineMap&               lines,
    struct ExpansionRequest const& request
  ) -> std::expected<std::vector<char>, script::IncludeError>;
};

struct ExpansionRequest {
  std::wstring const&    path;
  std::span<char const>  source;
  script::Cache          cache;
  script::DialectProfile profile;
  bool                   retain{};
};

[[nodiscard]] auto
source_error(script::LineMap const& lines, int line, std::wstring_view message, std::wstring_view source)
  -> std::wstring;
using CommonFields = world::Slots<script::ScriptValue>::Map;
[[nodiscard]] auto read_common(record::RecordBuffer const& record, script::TypeRegistry& types, bool replay)
  -> std::optional<CommonFields>;

[[nodiscard]] auto write_common(record::RecordBuffer& record, auto const& rows) -> bool {
  for (auto const& [key, item]: rows) {
    auto bytes = script::encode_record(item.cell());
    if (bytes.empty() || bytes.size() > std::numeric_limits<int>::max()) return false;
    if (
      !record.SetRecordAsInteger(std::string(key.c_str()) + "_size", static_cast<int>(bytes.size()))
      || !record.SetRecord(key, bytes.data(), bytes.size())
    )
      return false;
  }
  return true;
}

template<class Owner, class Hooks, class Run = std::vector<Owner>>
class ScriptManagerHost: public script::ScriptGroup<Owner, script::ScriptValue, Hooks, Run> {
 public:
  using script::ScriptGroup<Owner, script::ScriptValue, Hooks, Run>::ScriptGroup;
  std::optional<Callback<void()>> cancel;

  void stop_loading() {
    if (auto action = std::exchange(cancel, std::nullopt)) (*action)();
  }

  auto running() -> Run& { return this->table().running(); }

  void dispatch(int type, auto&& fail) {
    this->work(type, [&](Owner const& item, bool ending, char const* event) {
      if (ending && item->TakeObjectDelete()) cleanup(item);
      if (!item->IsEventExists(event) || item->Run(event)) return true;
      fail(item->GetErrorMessage());
      return false;
    });
  }

  static void cleanup(Owner const& item) {
    if (item != nullptr && item->GetObjectManager() != nullptr)
      item->GetObjectManager()->DeleteObjectByScriptID(item->GetScriptID());
  }

  void start_script(std::int64_t id, bool worker, auto&& load, auto&& fail) {
    this->table().start(id, worker, load, [&](Owner const& item) {
      if (item->IsEventExists("Initialize") && !item->Run("Initialize")) fail(item->GetErrorMessage());
      return !item->IsError();
    });
  }

  [[nodiscard]] auto load_script(std::wstring const& path, Owner const& item, auto&& fail) -> std::int64_t {
    if (item == nullptr) return -1;
    auto const id = item->GetScriptID();
    bool const ok =
      item->SetSourceFromFile(path) && item->Compile() && (!item->IsEventExists("Loading") || item->Run("Loading"));
    if (!ok) fail(item->GetErrorMessage());
    this->table().publish(item, ok);
    return ok ? id : -1;
  }

  void notify(int type, std::span<script::ScriptValue const> args) {
    this->broadcast([&](Owner const& item) {
      item->RequestEvent(type, args);
      return !item->IsError();
    });
  }
};
}  // namespace engine::runtime
