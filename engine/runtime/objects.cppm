export module dnc.engine.runtime.objects;
import std;
import dnc.engine.math;
import dnc.engine.world;
import dnc.engine.scene;
import dnc.engine.script.dx_objects;
import dnc.engine.runtime.sound;

export namespace engine::runtime {
template<class Entry, class Texture, class Shader>
class DxObjectManager: public script::DxObjectTable<Entry, Texture, Shader> {
  using Table   = script::DxObjectTable<Entry, Texture, Shader>;
  using Pointer = decltype(std::declval<Entry const&>().operator->());
  // A detached object can keep a vacant id reserved until its last external owner goes away.
  std::vector<Pointer> shells_;

 public:
  using Table::buckets_;
  using Table::legacy_;
  using Table::props_;
  using Table::Resolve;
  using Table::Sprite;
  using Table::sprites_;
  using Table::Table;
  using Table::world_;
  using Slot = world::Slot;
  int item_code{}, shot_code{};

  [[nodiscard]] int GetMaxObject() const noexcept { return this->limit_; }

  void SetMaxObject(int max) { this->set_limit(max); }

  [[nodiscard]] int GetAliveObjectCount() const noexcept {
    return static_cast<int>(world_.capacity() - world_.unused());
  }

  void EnsureSpace() { this->ensure_space(); }

  [[nodiscard]] auto GetValidObjectIdentifier() { return this->valid_ids(); }

  [[nodiscard]] auto GetObject(int id) const -> Entry {
    return id < 0 ? Entry{} : this->acquire(static_cast<unsigned>(id));
  }

  [[nodiscard]] auto Legacy(unsigned id, Slot slot) const -> Pointer {
    if (slot.kind() != world::Kind::legacy || id >= legacy_.size()) return nullptr;
    return legacy_[id].operator->();
  }

  [[nodiscard]] auto GetObjectPointer(unsigned id) -> Pointer { return Legacy(id, Resolve(id)); }

  [[nodiscard]] bool Shot(unsigned id) const { return world_.kind(id) == world::Kind::shot; }

  [[nodiscard]] bool Item(unsigned id) const { return world_.kind(id) == world::Kind::item; }

  [[nodiscard]] bool Body(unsigned id) const { return Item(id) || Shot(id); }

  [[nodiscard]] unsigned Index(unsigned id) const { return world_.row(id); }

  [[nodiscard]] int shot_type(int id) const {
    if (id < 0 || !Shot(static_cast<unsigned>(id))) return -1;
    return shot_code + static_cast<int>(this->shots_.form(Index(static_cast<unsigned>(id))));
  }

  auto& DrawData(Slot slot) { return this->draw_data(slot); }

  auto& DrawData(unsigned id) { return DrawData(Resolve(id)); }

  auto& BodyColor(Slot slot) { return DrawData(slot).color[slot.row]; }

  void BodyAlpha(Slot slot, int a) { BodyColor(slot) = session::set_color_a(BodyColor(slot), a); }

  unsigned& Props(unsigned id) { return props_[id]; }

  auto* RenderAt(int id) {
    if (id < 0) return static_cast<decltype(std::declval<Pointer>()->RenderPart())>(nullptr);
    auto* obj = GetObjectPointer(static_cast<unsigned>(id));
    return obj ? obj->RenderPart() : nullptr;
  }

  bool Renderable(int id) {
    if (id < 0) return false;
    auto s = Resolve(static_cast<unsigned>(id));
    return s.body() || s.kind() == world::Kind::sprite || RenderAt(id);
  }

  auto ShaderAt(int id) -> Shader {
    if (id < 0) return {};
    auto s = Resolve(static_cast<unsigned>(id));
    if (s.body()) return DrawData(s).shader[s.row];
    if (s.kind() == world::Kind::sprite) return sprites_.shader[s.row];
    auto* render = RenderAt(id);
    return render ? render->GetShader() : Shader{};
  }

  void SetObjectShader(int id, Shader shader) {
    if (id < 0) return;
    auto s = Resolve(static_cast<unsigned>(id));
    if (s.body()) DrawData(s).shader[s.row] = shader;
    else if (s.kind() == world::Kind::sprite) sprites_.shader[s.row] = shader;
    else if (auto* render = RenderAt(id)) render->SetShader(shader);
  }

  void Primitive(int id, auto&& apply) {
    if (id < 0) return;
    if (Sprite(static_cast<unsigned>(id))) {
      auto sprite = this->Row(static_cast<unsigned>(id));
      apply(&sprite);
    } else if (auto* obj = GetObjectPointer(static_cast<unsigned>(id)))
      if (auto* prim = obj->PrimPart()) apply(prim);
  }

  void detach(unsigned id) {
    if (id < shells_.size())
      if (auto* old = std::exchange(shells_[id], nullptr)) old->SetObjectManager(nullptr);
  }

  void disconnect() {
    for (auto* obj: shells_)
      if (obj) obj->SetObjectManager(nullptr);
    shells_.clear();
  }

  void recycle(Pointer object) {
    if (!object || object->idObject_ < 0) return;
    auto id = static_cast<unsigned>(object->idObject_);
    if (id < shells_.size() && shells_[id] == object) {
      shells_[id] = nullptr;
      world_.recycle(id);
    }
  }

  void attach(auto* host, Pointer object, unsigned id) {
    if (!object || id >= world_.capacity()) return;
    if (id >= shells_.size()) shells_.resize(static_cast<std::size_t>(id) + 1);
    if (shells_[id] != object) detach(id);
    shells_[id]              = object;
    object->idObject_        = static_cast<int>(id);
    object->trace_generation = world_.current(id).generation;
    object->SetObjectManager(host);
  }

  auto insert(auto* host, Entry const& entry, bool active) -> int {
    return this->insert_object(entry, active, [&](Entry const& obj, int id) {
      if (id >= 0) attach(host, obj.operator->(), static_cast<unsigned>(id));
    });
  }

  void assign(auto& host, unsigned id, Entry const& obj, bool active) {
    if (obj == nullptr) return;
    if (!world_.capacity()) this->grow(this->limit_);
    if (id >= world_.capacity()) return;
    this->properties_.release(Props(id));
    if (Sprite(id)) sprites_.erase(Index(id));
    if (Shot(id)) host.ReleaseShot(id);
    else if (Item(id)) host.ReleaseItem(Index(id));
    if (world_.assign(id)) ++this->totalObjectCreateCount_;
    legacy_[id] = obj;
    attach(&host, obj.operator->(), id);
    if (active) {
      obj->bActive_ = true;
      world_.activate(id, obj->requiresTick_);
    }
  }

  void ActivateObject(int id, bool active) { this->activate_object(id, active); }

  void erase_owned(std::int64_t script_id, auto remove) {
    if (script_id != -1)
      this->delete_by_script_id(script_id, [](Entry const& obj) { return obj->GetScriptID(); }, remove);
  }

  void release_all(auto& host, auto stop) {
    disconnect();
    for (unsigned id = 0; id < world_.capacity(); ++id) {
      if (Shot(id)) host.ReleaseShot(id);
      else if (Item(id)) host.ReleaseItem(Index(id));
    }
    this->mapReservedSound_.clear();
    for (auto const& obj: legacy_)
      if (obj != nullptr) stop(obj);
    host.CompactBodies(true);
    this->reset_table();
  }

  [[nodiscard]] bool update(auto& host, auto active) {
    this->compact([](Entry& obj) {
      if (obj == nullptr) return false;
      obj = Entry{};
      return true;
    });
    host.CompactBodies();
    active();
    return this->flush_sounds();
  }

  int GetRenderBucketCapacity() const { return static_cast<int>(buckets_.size()); }

  void SetRenderBucketCapacity(int count) {
    if (count > 0) buckets_.resize(static_cast<std::size_t>(count));
  }

  void ClearRenderObject() { buckets_.clear_buckets(); }

  void SetShader(Shader shader, double start, double end) { buckets_.set_shader_range(shader, start, end); }

  void ResetShader() { buckets_.reset_all_shaders(); }

  void ResetShader(double start, double end) { buckets_.reset_shader_range(start, end); }

  auto GetShader(int index) -> Shader { return buckets_.shader_at(index); }

  void ReserveSound(Player const& player, SoundPlayerState::PlayStyle const& style) { this->reserve(player, style); }

  void DeleteReservedSound(Player const& player) { this->cancel(player); }

  void SetFogParam(bool enabled, std::uint32_t color, float start, float end) {
    buckets_.set_fog(enabled, color, start, end);
  }

  [[nodiscard]] std::int64_t GetTotalObjectCreateCount() const noexcept { return this->totalObjectCreateCount_; }

  [[nodiscard]] bool IsFogEnable() const noexcept { return buckets_.fog_enabled_; }

  [[nodiscard]] auto GetFogColor() const { return buckets_.fog_color_; }

  [[nodiscard]] float GetFogStart() const { return buckets_.fog_start_; }

  [[nodiscard]] float GetFogEnd() const { return buckets_.fog_end_; }
};
}  // namespace engine::runtime
