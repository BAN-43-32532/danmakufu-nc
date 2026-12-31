module dnc.engine.script;
import std;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;

namespace engine::script {
struct ArrayStorage {
  enum class StorageMode : std::uint8_t { empty, real, small_real, character, array };

  struct SmallNumbers {
    std::array<double, 4> values{};
    std::size_t           size{};
  };

  void*       descriptor{};
  std::size_t references{1};
  // Only immutable arrays crossing a VM/thread boundary need atomic ownership.
  bool        shared{};

  auto unique() noexcept -> bool { return !shared && references == 1; }

  StorageMode                mode{StorageMode::empty};
  // Advisory only. A value may be shared by multiple script worlds.
  std::atomic<std::uint32_t> hint{std::numeric_limits<std::uint32_t>::max()};

  // The active container owns nontrivial elements. Its lifetime begins at
  // construct_at and ends at clear(), without an extra per-array allocation.
  alignas(SmallNumbers) std::array<std::byte, sizeof(SmallNumbers)> payload;

  template<class T>
  [[nodiscard]] auto slot() noexcept -> T* {
    static_assert(sizeof(T) <= sizeof(payload) && alignof(T) <= alignof(SmallNumbers));
    void* address = payload.data();
    return static_cast<T*>(address);
  }

  template<class T>
  [[nodiscard]] auto active() const noexcept -> T const& {
    void const* address = payload.data();
    return *std::launder(static_cast<T const*>(address));
  }

  [[nodiscard]] auto numbers() noexcept -> std::vector<double>& { return *std::launder(slot<std::vector<double>>()); }

  [[nodiscard]] auto numbers() const noexcept -> std::vector<double> const& { return active<std::vector<double>>(); }

  [[nodiscard]] auto small_numbers() noexcept -> SmallNumbers& { return *std::launder(slot<SmallNumbers>()); }

  [[nodiscard]] auto small_numbers() const noexcept -> SmallNumbers const& { return active<SmallNumbers>(); }

  [[nodiscard]] auto points() noexcept -> std::u32string& { return *std::launder(slot<std::u32string>()); }

  [[nodiscard]] auto points() const noexcept -> std::u32string const& { return active<std::u32string>(); }

  [[nodiscard]] auto values() noexcept -> std::vector<Value>& { return *std::launder(slot<std::vector<Value>>()); }

  [[nodiscard]] auto values() const noexcept -> std::vector<Value> const& { return active<std::vector<Value>>(); }

  explicit ArrayStorage(void* type): descriptor(type) {}

  ArrayStorage(ArrayStorage const& from): descriptor(from.descriptor), mode(from.mode) {
    if (mode == StorageMode::real) std::construct_at(slot<std::vector<double>>(), from.numbers());
    else if (mode == StorageMode::small_real) std::construct_at(slot<SmallNumbers>(), from.small_numbers());
    else if (mode == StorageMode::character) std::construct_at(slot<std::u32string>(), from.points());
    else if (mode == StorageMode::array) std::construct_at(slot<std::vector<Value>>(), from.values());
  }

  ArrayStorage(ArrayStorage&&)                         = delete;
  auto operator=(ArrayStorage&&) -> ArrayStorage&      = delete;
  auto operator=(ArrayStorage const&) -> ArrayStorage& = delete;

  auto clear() noexcept -> void {
    if (mode == StorageMode::real) std::destroy_at(&numbers());
    else if (mode == StorageMode::small_real) std::destroy_at(&small_numbers());
    else if (mode == StorageMode::character) std::destroy_at(&points());
    else if (mode == StorageMode::array) std::destroy_at(&values());
    mode = StorageMode::empty;
  }

  ~ArrayStorage() { clear(); }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    if (mode == StorageMode::real) return numbers().size();
    if (mode == StorageMode::small_real) return small_numbers().size;
    if (mode == StorageMode::character) return points().size();
    return mode == StorageMode::empty ? 0 : values().size();
  }

  [[nodiscard]] auto at(std::size_t i) const noexcept -> Value {
    if (mode == StorageMode::real) return Value(numbers()[i]);
    if (mode == StorageMode::small_real) return Value(small_numbers().values[i]);
    if (mode == StorageMode::character) return Value(points()[i]);
    return values()[i];
  }

  auto prepare(Kind incoming) -> void {
    if (
      mode == StorageMode::array
      || (incoming == Kind::real && (mode == StorageMode::real || mode == StorageMode::small_real))
      || (incoming == Kind::character && mode == StorageMode::character)
    )
      return;
    if (mode == StorageMode::empty && incoming == Kind::real) {
      std::construct_at(slot<SmallNumbers>());
      mode = StorageMode::small_real;
    } else if (mode == StorageMode::empty && incoming == Kind::character) {
      std::construct_at(slot<std::u32string>());
      mode = StorageMode::character;
    } else {
      std::vector<Value> converted;
      auto const         count = size();
      converted.reserve(count + 1);
      for (std::size_t i = 0; i < count; ++i) converted.push_back(at(i));
      clear();
      std::construct_at(slot<std::vector<Value>>(), std::move(converted));
      mode = StorageMode::array;
    }
  }

  auto push(Value const& x) -> void {
    prepare(x.kind());
    if (mode == StorageMode::small_real) {
      if (small_numbers().size < small_numbers().values.size()) {
        small_numbers().values[small_numbers().size++] = x.real();
      } else {
        std::array const tail{x.real()};
        append_numbers(tail);
      }
    } else if (mode == StorageMode::real) numbers().push_back(x.real());
    else if (mode == StorageMode::character) points().push_back(static_cast<char32_t>(x.scalar()));
    else values().push_back(x);
  }

  auto assign_numbers(std::span<double const> data) -> void {
    prepare(Kind::real);
    if (mode == StorageMode::small_real) {
      small_numbers().size = 0;
      append_numbers(data);
    } else numbers().assign_range(data);
  }

  auto append_numbers(std::span<double const> data) -> void {
    if (mode == StorageMode::real) {
      numbers().append_range(data);
      return;
    }
    auto const total = small_numbers().size + data.size();
    if (total <= small_numbers().values.size()) {
      ranges::copy(data, std::span{small_numbers().values}.subspan(small_numbers().size).begin());
      small_numbers().size = total;
      return;
    }
    std::vector<double> promoted;
    promoted.reserve(total);
    promoted.append_range(number_data());
    promoted.append_range(data);
    std::destroy_at(&small_numbers());
    std::construct_at(slot<std::vector<double>>(), std::move(promoted));
    mode = StorageMode::real;
  }

  auto set_number(std::size_t index, double value) -> void {
    if (mode == StorageMode::small_real) small_numbers().values[index] = value;
    else numbers()[index] = value;
  }

  [[nodiscard]] auto number_data() const noexcept -> std::span<double const> {
    if (mode == StorageMode::small_real) return {small_numbers().values.data(), small_numbers().size};
    return numbers();
  }
};

static_assert(sizeof(ArrayStorage) <= 64 && alignof(ArrayStorage) >= 2);

Value::Value(std::unique_ptr<ArrayStorage> data) noexcept {
  // Ownership passes into the tagged word. Further copies use the intrusive count.
  auto const address = std::uint64_t{std::bit_cast<std::uintptr_t>(data.release())};
  if (address > payload) std::abort();
  bits_ = heap_array_tag | address;
}

auto Value::sequence(void* descriptor) -> Value {
  auto const addr = std::uint64_t{std::bit_cast<std::uintptr_t>(descriptor)};
  if (addr > payload) return Value(std::make_unique<ArrayStorage>(descriptor));
  Value result;
  result.bits_ = inline_array_tag | addr;
  return result;
}

auto Value::numbers(void* descriptor, std::span<double const> data) -> Value {
  auto result = sequence(descriptor);
  if (!data.empty()) {
    result.detach();
    auto* p = result.storage();
    p->assign_numbers(data);
  }
  return result;
}

// Each machine retains its last coordinate packet. A nested or escaped
// argument keeps the old allocation alive and forces a fresh packet.
auto Value::pair(void* type, double x, double y) -> Value {
  if (
    bits_ < heap_array_tag
    || !storage()->unique()
    || descriptor() != type
    || element_kind() != Kind::real
    || size() != 2
  ) {
    std::array data{x, y};
    *this = numbers(type, data);
  } else {
    storage()->set_number(0, x);
    storage()->set_number(1, y);
  }
  return *this;
}

auto Value::string(void* descriptor, std::wstring_view text) -> Value {
  auto result = sequence(descriptor);
  if (text.empty()) return result;
  result.detach();
  auto* p = result.storage();
  p->prepare(Kind::character);
  // UTF-16 unit count is an upper bound, including malformed input.
  p->points().resize_and_overwrite(text.size(), [&](char32_t* dest, std::size_t) noexcept {
    auto* next = dest;
    while (!text.empty()) *next++ = engine::text::take_point(text);
    return static_cast<std::size_t>(next - dest);
  });
  return result;
}

auto Value::string_utf8(void* descriptor, std::string_view text) -> Value {
  auto result = sequence(descriptor);
  if (text.empty()) return result;
  result.detach();
  auto* p = result.storage();
  p->prepare(Kind::character);
  bool valid = true;
  p->points().resize_and_overwrite(text.size(), [&](char32_t* dest, std::size_t) noexcept {
    std::size_t out{}, i{};
    while (i < text.size()) {
      auto const b0 = static_cast<unsigned char>(text[i]);
      if (b0 < 0x80u) {
        dest[out++] = b0;
        ++i;
        continue;
      }
      unsigned const count = b0 >= 0xc2u && b0 <= 0xdfu ? 2u
                           : b0 >= 0xe0u && b0 <= 0xefu ? 3u
                           : b0 >= 0xf0u && b0 <= 0xf4u ? 4u
                                                        : 0u;
      if (!count || i + count > text.size()) {
        valid = false;
        break;
      }
      auto const b1 = static_cast<unsigned char>(text[i + 1]);
      if (
        (b1 & 0xc0u) != 0x80u
        || (b0 == 0xe0u && b1 < 0xa0u)
        || (b0 == 0xedu && b1 >= 0xa0u)
        || (b0 == 0xf0u && b1 < 0x90u)
        || (b0 == 0xf4u && b1 >= 0x90u)
      ) {
        valid = false;
        break;
      }
      char32_t cp = b0 & (count == 2 ? 0x1fu : count == 3 ? 0x0fu : 0x07u);
      for (unsigned j = 1; j < count; ++j) {
        auto const byte = static_cast<unsigned char>(text[i + j]);
        if ((byte & 0xc0u) != 0x80u) {
          valid = false;
          break;
        }
        cp = (cp << 6u) | (byte & 0x3fu);
      }
      if (!valid) break;
      dest[out++] = cp;
      i          += count;
    }
    return valid ? out : std::size_t{};
  });
  return result;
}

auto Value::utf8() const -> std::string {
  std::string                 result;
  [[maybe_unused]] auto const view{utf8({}, result)};
  return result;
}

auto Value::utf8(std::span<char> buffer, std::string& overflow) const -> std::string_view {
  auto const text = points();
  overflow.clear();
  if (text.empty()) return {};
  std::size_t used{};
  for (std::size_t i = 0; i < text.size(); ++i) {
    auto const cp = text[i];
    if (!engine::text::scalar(cp)) {
      overflow.clear();
      return {};
    }
    auto const bytes = cp < 0x80u ? 1u : cp < 0x800u ? 2u : cp < 0x10000u ? 3u : 4u;
    if (buffer.size() - used < bytes) {
      // Preserve the encoded prefix and reserve enough space for every remaining scalar.
      overflow.resize(used + 4 * (text.size() - i));
      if (used) ranges::copy(buffer.first(used), overflow.begin());
      buffer = std::span<char>{overflow};
    }
    auto* next = buffer.data() + used;
    used      += bytes;
    if (cp < 0x80u) *next++ = static_cast<char>(cp);
    else if (cp < 0x800u) {
      *next++ = static_cast<char>(0xc0u | (cp >> 6u));
      *next++ = static_cast<char>(0x80u | (cp & 0x3fu));
    } else if (cp < 0x10000u) {
      *next++ = static_cast<char>(0xe0u | (cp >> 12u));
      *next++ = static_cast<char>(0x80u | ((cp >> 6u) & 0x3fu));
      *next++ = static_cast<char>(0x80u | (cp & 0x3fu));
    } else {
      *next++ = static_cast<char>(0xf0u | (cp >> 18u));
      *next++ = static_cast<char>(0x80u | ((cp >> 12u) & 0x3fu));
      *next++ = static_cast<char>(0x80u | ((cp >> 6u) & 0x3fu));
      *next++ = static_cast<char>(0x80u | (cp & 0x3fu));
    }
  }
  if (!overflow.empty()) overflow.resize(used);
  return {buffer.data(), used};
}

auto Value::descriptor() const noexcept -> void* {
  if (!is_array()) return nullptr;
  return inline_empty() ? std::bit_cast<void*>(static_cast<std::uintptr_t>(bits_ & payload)) : storage()->descriptor;
}

auto Value::published() const noexcept -> bool { return bits_ >= heap_array_tag && storage()->shared; }

auto Value::writable() const noexcept -> bool { return bits_ >= heap_array_tag && storage()->unique(); }

auto Value::publish() const noexcept -> void {
  if (bits_ < heap_array_tag) return;
  auto* p = storage();
  if (p->shared) return;
  if (p->mode == ArrayStorage::StorageMode::array)
    for (auto const& child: p->values()) child.publish();
  p->shared = true;
}

auto Value::retain() const noexcept -> void {
  if (boxed_integer()) {
    wide()->references.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  auto* p = storage();
  if (p->shared) std::atomic_ref(p->references).fetch_add(1, std::memory_order_relaxed);
  else ++p->references;
}

auto Value::release() const noexcept -> void {
  if (boxed_integer()) {
    auto* box = wide();
    if (box->references.fetch_sub(1, std::memory_order_acq_rel) == 1) delete box;
    return;
  }
  auto*      p = storage();
  auto const last =
    p->shared ? std::atomic_ref(p->references).fetch_sub(1, std::memory_order_acq_rel) == 1 : --p->references == 0;
  if (!last) return;
  std::unique_ptr<ArrayStorage> retired(p);
}

auto Value::size() const noexcept -> std::size_t { return bits_ < heap_array_tag ? 0 : storage()->size(); }

auto Value::element_kind() const noexcept -> Kind {
  if (bits_ < heap_array_tag) return Kind::empty;
  switch (storage()->mode) {
  case ArrayStorage::StorageMode::real      :
  case ArrayStorage::StorageMode::small_real: return Kind::real;
  case ArrayStorage::StorageMode::character : return Kind::character;
  case ArrayStorage::StorageMode::array     : {
    auto const& values = storage()->values();
    if (values.empty()) return Kind::empty;
    auto const kind = values.front().kind();
    if (kind != Kind::integer && kind != Kind::boolean) return Kind::array;
    return ranges::all_of(values, [kind](Value const& v) { return v.kind() == kind; }) ? kind : Kind::array;
  }
  case ArrayStorage::StorageMode::empty: return Kind::empty;
  }
  std::unreachable();
}

auto Value::at(std::size_t i) const noexcept -> Value { return i < size() ? storage()->at(i) : Value{}; }

auto Value::points() const noexcept -> std::u32string_view {
  if (bits_ < heap_array_tag || storage()->mode != ArrayStorage::StorageMode::character) return {};
  auto const& v = storage()->points();
  return {v.data(), v.size()};
}

auto Value::name_hint() const noexcept -> std::uint32_t {
  return bits_ >= heap_array_tag ? storage()->hint.load(std::memory_order_relaxed)
                                 : std::numeric_limits<std::uint32_t>::max();
}

auto Value::remember_name(std::uint32_t id) const noexcept -> void {
  if (bits_ >= heap_array_tag) storage()->hint.store(id, std::memory_order_relaxed);
}

auto Value::detach() -> void {
  if (!is_array()) return;
  if (inline_empty()) {
    *this = Value(std::make_unique<ArrayStorage>(descriptor()));
    return;
  }
  if (storage()->unique()) return;
  *this = Value(std::make_unique<ArrayStorage>(*storage()));
}

auto Value::append(void* descriptor, Value const& x) -> void {
  // Detach from the previous value before inserting it. Retaining the same
  // storage inside itself would create a cycle during publication.
  if (this == &x) return append(descriptor, Value(x));
  if (!is_array()) *this = sequence(descriptor);
  detach();
  storage()->hint.store(0, std::memory_order_relaxed);
  storage()->descriptor = descriptor;
  storage()->push(x);
}

auto Value::concat(Value const& other) -> void {
  // Capture the source length once. at() returns an owning value even
  // for self-concatenation, so growth cannot invalidate a borrowed element.
  if (!other.size()) return;
  if (!size()) {
    *this = other;
    return;
  }

  detach();
  storage()->hint.store(0, std::memory_order_relaxed);
  auto*       dst = storage();
  auto const* src = other.storage();
  if (dst->mode == ArrayStorage::StorageMode::character && src->mode == ArrayStorage::StorageMode::character) {
    dst->points().append(src->points());
    return;
  }
  if (
    dst != src
    && (dst->mode == ArrayStorage::StorageMode::real || dst->mode == ArrayStorage::StorageMode::small_real)
    && (src->mode == ArrayStorage::StorageMode::real || src->mode == ArrayStorage::StorageMode::small_real)
  ) {
    dst->append_numbers(src->number_data());
    return;
  }
  auto const n = other.size();
  for (std::size_t i = 0; i < n; ++i) dst->push(other.at(i));
}

auto Value::replace(std::size_t index, Value const& x) -> void {
  if (index >= size()) return;
  if (this == &x) return replace(index, Value(x));
  detach();
  storage()->hint.store(0, std::memory_order_relaxed);
  auto* p = storage();
  p->prepare(x.kind());
  if (p->mode == ArrayStorage::StorageMode::real || p->mode == ArrayStorage::StorageMode::small_real)
    p->set_number(index, x.real());
  else if (p->mode == ArrayStorage::StorageMode::character) p->points()[index] = static_cast<char32_t>(x.scalar());
  else p->values()[index] = x;
}
}  // namespace engine::script
