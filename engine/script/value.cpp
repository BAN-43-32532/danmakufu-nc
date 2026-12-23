module dnc.engine.script;
import std;
import dnc.engine.assets.unicode;

namespace engine::script {
struct ArrayStorage {
  void*       descriptor{};
  std::size_t references{1};
  // Only immutable arrays crossing a VM/thread boundary need atomic ownership.
  bool        shared{};

  auto unique() noexcept -> bool { return !shared && references == 1; }

  Kind                       mode{Kind::empty};
  // Advisory only. A value may be shared by multiple script worlds.
  std::atomic<std::uint32_t> hint{std::numeric_limits<std::uint32_t>::max()};

  union {
    std::vector<double> numbers;
    std::u32string      points;
    std::vector<Value>  values;
  };

  explicit ArrayStorage(void* type): descriptor(type) {}

  ArrayStorage(ArrayStorage const& from): descriptor(from.descriptor), mode(from.mode) {
    if (mode == Kind::real) std::construct_at(&numbers, from.numbers);
    else if (mode == Kind::character) std::construct_at(&points, from.points);
    else if (mode == Kind::array) std::construct_at(&values, from.values);
  }

  ArrayStorage(ArrayStorage&&)                         = delete;
  auto operator=(ArrayStorage&&) -> ArrayStorage&      = delete;
  auto operator=(ArrayStorage const&) -> ArrayStorage& = delete;

  void clear() noexcept {
    if (mode == Kind::real) std::destroy_at(&numbers);
    else if (mode == Kind::character) std::destroy_at(&points);
    else if (mode == Kind::array) std::destroy_at(&values);
    mode = Kind::empty;
  }

  ~ArrayStorage() { clear(); }

  [[nodiscard]] auto size() const noexcept -> std::size_t {
    if (mode == Kind::real) return numbers.size();
    if (mode == Kind::character) return points.size();
    return mode == Kind::empty ? 0 : values.size();
  }

  [[nodiscard]] auto at(std::size_t i) const noexcept -> Value {
    if (mode == Kind::real) return Value(numbers[i]);
    if (mode == Kind::character) return Value(points[i]);
    return values[i];
  }

  void prepare(Kind incoming) {
    if (mode == Kind::array || (incoming == mode && mode != Kind::empty)) return;
    if (mode == Kind::empty && incoming == Kind::real) {
      std::construct_at(&numbers);
      mode = incoming;
    } else if (mode == Kind::empty && incoming == Kind::character) {
      std::construct_at(&points);
      mode = incoming;
    } else {
      std::vector<Value> converted;
      auto const         count = size();
      converted.reserve(count + 1);
      for (std::size_t i = 0; i < count; ++i) converted.push_back(at(i));
      clear();
      std::construct_at(&values, std::move(converted));
      mode = Kind::array;
    }
  }

  void push(Value const& x) {
    prepare(x.kind());
    if (mode == Kind::real) numbers.push_back(x.real());
    else if (mode == Kind::character) points.push_back(static_cast<char32_t>(x.scalar()));
    else values.push_back(x);
  }
};

static_assert(sizeof(ArrayStorage) <= 64 && alignof(ArrayStorage) >= 2);

Value::Value(std::unique_ptr<ArrayStorage> data) noexcept {
  // Ownership passes into the tagged word. Further copies use the intrusive count.
  auto const address = std::bit_cast<std::uintptr_t>(data.release());
  if (address > payload) std::abort();
  bits_ = array | address;
}

auto Value::sequence(void* descriptor) -> Value {
  auto const addr = std::bit_cast<std::uintptr_t>(descriptor);
  if (addr > (payload >> 1U)) return Value(std::make_unique<ArrayStorage>(descriptor));
  Value result;
  result.bits_ = array | (addr << 1U) | 1U;
  return result;
}

auto Value::numbers(void* descriptor, std::span<double const> data) -> Value {
  auto result = sequence(descriptor);
  if (!data.empty()) {
    result.detach();
    auto* p = result.storage();
    p->prepare(Kind::real);
    p->numbers.assign_range(data);
  }
  return result;
}

// Each machine retains its last coordinate packet. A nested or escaped
// argument keeps the old allocation alive and forces a fresh packet.
auto Value::pair(void* type, double x, double y) -> Value {
  if (
    !is_array()
    || inline_empty()
    || !storage()->unique()
    || descriptor() != type
    || element_kind() != Kind::real
    || size() != 2
  ) {
    std::array data{x, y};
    *this = numbers(type, data);
  } else {
    auto& v = storage()->numbers;
    v[0]    = x;
    v[1]    = y;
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
  p->points.resize_and_overwrite(text.size(), [&](char32_t* dest, std::size_t) noexcept {
    auto* next = dest;
    while (!text.empty()) *next++ = engine::text::take_point(text);
    return static_cast<std::size_t>(next - dest);
  });
  return result;
}

auto Value::descriptor() const noexcept -> void* {
  if (!is_array()) return nullptr;
  return inline_empty() ? std::bit_cast<void*>((bits_ & payload) >> 1U) : storage()->descriptor;
}

auto Value::published() const noexcept -> bool { return is_array() && !inline_empty() && storage()->shared; }

auto Value::writable() const noexcept -> bool { return is_array() && !inline_empty() && storage()->unique(); }

void Value::publish() const noexcept {
  if (!is_array() || inline_empty()) return;
  auto* p = storage();
  if (p->shared) return;
  if (p->mode == Kind::array)
    for (auto const& child: p->values) child.publish();
  p->shared = true;
}

void Value::retain() const noexcept {
  auto* p = storage();
  if (p->shared) std::atomic_ref(p->references).fetch_add(1, std::memory_order_relaxed);
  else ++p->references;
}

void Value::release() const noexcept {
  auto*      p = storage();
  auto const last =
    p->shared ? std::atomic_ref(p->references).fetch_sub(1, std::memory_order_acq_rel) == 1 : --p->references == 0;
  if (!last) return;
  std::unique_ptr<ArrayStorage> retired(p);
}

auto Value::size() const noexcept -> std::size_t { return !is_array() || inline_empty() ? 0 : storage()->size(); }

auto Value::element_kind() const noexcept -> Kind {
  return !is_array() || inline_empty() ? Kind::empty : storage()->mode;
}

auto Value::at(std::size_t i) const noexcept -> Value { return i < size() ? storage()->at(i) : Value{}; }

auto Value::points() const noexcept -> std::u32string_view {
  if (!is_array() || inline_empty() || storage()->mode != Kind::character) return {};
  auto const& v = storage()->points;
  return {v.data(), v.size()};
}

auto Value::name_hint() const noexcept -> std::uint32_t {
  return is_array() && !inline_empty() ? storage()->hint.load(std::memory_order_relaxed)
                                       : std::numeric_limits<std::uint32_t>::max();
}

void Value::remember_name(std::uint32_t id) const noexcept {
  if (is_array() && !inline_empty()) storage()->hint.store(id, std::memory_order_relaxed);
}

void Value::detach() {
  if (!is_array()) return;
  if (inline_empty()) {
    *this = Value(std::make_unique<ArrayStorage>(descriptor()));
    return;
  }
  if (storage()->unique()) return;
  *this = Value(std::make_unique<ArrayStorage>(*storage()));
}

void Value::append(void* descriptor, Value const& x) {
  // Detach from the previous value before inserting it. Retaining the same
  // storage inside itself would create a cycle during publication.
  if (this == &x) return append(descriptor, Value(x));
  if (!is_array()) *this = sequence(descriptor);
  detach();
  storage()->hint.store(0, std::memory_order_relaxed);
  storage()->descriptor = descriptor;
  storage()->push(x);
}

void Value::concat(Value const& other) {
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
  if (dst->mode == Kind::character && src->mode == Kind::character) {
    dst->points.append(src->points);
    return;
  }
  if (dst != src && dst->mode == Kind::real && src->mode == Kind::real) {
    dst->numbers.append_range(src->numbers);
    return;
  }
  auto const n = other.size();
  for (std::size_t i = 0; i < n; ++i) dst->push(other.at(i));
}

void Value::replace(std::size_t index, Value const& x) {
  if (index >= size()) return;
  if (this == &x) return replace(index, Value(x));
  detach();
  storage()->hint.store(0, std::memory_order_relaxed);
  auto* p = storage();
  p->prepare(x.kind());
  if (p->mode == Kind::real) p->numbers[index] = x.real();
  else if (p->mode == Kind::character) p->points[index] = static_cast<char32_t>(x.scalar());
  else p->values[index] = x;
}
}  // namespace engine::script
