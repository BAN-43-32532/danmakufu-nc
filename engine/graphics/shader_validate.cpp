module dnc.engine.graphics.shader;
import std;
import dnc.engine.graphics.spirv;

namespace ranges = std::ranges;

namespace engine::shader {
namespace {
using spv::Op;
using spv::Storage;
using spv::Word;
using enum Op;
using Words = std::vector<Word>;
using View  = std::span<Word const>;

enum class Role : std::uint8_t { missing, library, type, value, address, entry, target };

struct Definition {
  Role role{};
  Word type{}, storage{}, block{};
  bool interface{}, decorated{};
  Word builtin = std::numeric_limits<Word>::max();
};

// The generated subset has one function. Cross-block register state is
// carried by function variables, so a local SSA result must be used in its
// defining block. Only annotations, entry IDs and control targets may refer forward.
struct Verifier {
  std::vector<Definition> ids;
  Words                   targets, annotations;
  Word                    section{}, entry{}, model{}, block{};
  std::optional<Op>       merge;
  bool                    derivative_control{};
  bool                    shader{}, memory{}, origin{}, inside{}, ended{}, terminated{}, variables{};

  auto define(Word id, Definition definition) -> bool {
    if (!id || id >= ids.size() || ids[id].role != Role::missing) return false;
    definition.builtin   = ids[id].builtin;
    definition.interface = ids[id].interface;
    definition.decorated = ids[id].decorated;
    ids[id]              = definition;
    return true;
  }

  [[nodiscard]] auto is(Word id, Role role) const noexcept -> bool {
    return id && id < ids.size() && ids[id].role == role && (!ids[id].block || ids[id].block == block);
  }

  [[nodiscard]] auto values(View args) const noexcept -> bool {
    return ranges::all_of(args, [&](Word id) { return is(id, Role::value); });
  }

  auto advance(Word rank) noexcept -> bool {
    if (section > rank || ended) return false;
    section = rank;
    return true;
  }

  auto preamble(Op op, View a) -> bool {
    switch (op) {
    case capability:
      if (!advance(1) || a.size() != 1) return false;
      if (a[0] == 1) shader = true;
      if (a[0] == 51) derivative_control = true;
      return a[0] == 1 || a[0] == 50 || a[0] == 51;
    case import_set:
      return advance(3)
          && a.size() == 5
          && a[1] == 0x4c534c47
          && a[2] == 0x6474732e
          && a[3] == 0x3035342e
          && !a[4]
          && define(a[0], {Role::library});
    case memory_model:
      if (!advance(4) || memory || a.size() != 2 || a[0] || a[1] != 1) return false;
      memory = true;
      return true;
    case entry_point:
      if (
        !advance(5)
        || entry
        || a.size() < 4
        || (a[0] != 0 && a[0] != 4)
        || !a[1]
        || a[1] >= ids.size()
        || a[2] != 0x6e69616d
        || a[3]
      )
        return false;
      model = a[0];
      entry = a[1];
      for (auto const id: a.subspan(4)) {
        if (!id || id >= ids.size() || ids[id].interface) return false;
        ids[id].interface = true;
      }
      return true;
    case execution_mode:
      if (model == 4 && origin && a.size() == 2 && a[0] == entry && a[1] == 12) return advance(6);
      if (!advance(6) || model != 4 || origin || a.size() != 2 || a[0] != entry || a[1] != 7) return false;
      origin = true;
      return true;
    case decorate       :
    case member_decorate: {
      if (!advance(7) || a.size() < 2 || !a[0] || a[0] >= ids.size()) return false;
      annotations.push_back(a[0]);
      if (op == member_decorate) return a.size() == 4 && a[1] == 0 && a[2] == 35 && a[3] == 0;
      if (
        a[1] != 2
        && a[1] != 6
        && a[1] != 11
        && a[1] != 13
        && a[1] != 14
        && a[1] != 16
        && a[1] != 30
        && a[1] != 33
        && a[1] != 34
      )
        return false;
      if (a[1] == 11 || a[1] == 30) {
        if (a.size() != 3) return false;
        if (a[1] == 11) {
          if (model == 0 && a[2] > 1 && a[2] != 42) return false;
          if (model == 4 && a[2] != 15 && a[2] != 17 && a[2] != 22) return false;
          ids[a[0]].builtin = a[2];
        }
        if (ids[a[0]].decorated) return false;
        ids[a[0]].decorated = true;
      }
      return a.size() == ((a[1] == 2 || a[1] == 13 || a[1] == 14 || a[1] == 16) ? 2u : 3u);
    }
    default: return false;
    }
  }

  auto declaration(Op op, View a) -> bool {
    if (!advance(8) || a.empty()) return false;
    auto const type = [&](std::size_t n) {
      return a.size() == n && define(a[0], {Role::type, std::to_underlying(op)});
    };
    switch (op) {
    case type_void         :
    case type_bool         :
    case type_sampler      : return type(1);
    case type_int          : return type(3) && a[1] == 32 && a[2] < 2;
    case type_float        : return type(2) && a[1] == 32;
    case type_vector       : return a.size() == 3 && is(a[1], Role::type) && a[2] >= 2 && a[2] <= 4 && type(3);
    case type_image        : return a.size() == 8 && is(a[1], Role::type) && type(8);
    case type_function     :
    case type_struct       :
    case type_sampled_image: return a.size() == 2 && is(a[1], Role::type) && type(2);
    case type_array        : return a.size() == 3 && is(a[1], Role::type) && is(a[2], Role::value) && type(3);
    case type_pointer      : return a.size() == 3 && is(a[2], Role::type) && define(a[0], {Role::type, a[2], a[1] + 1});
    case constant          :
    case constant_composite:
      if (a.size() < 3 || !is(a[0], Role::type)) return false;
      if (op == constant ? a.size() != 3 : !values(a.subspan(2))) return false;
      return define(a[1], {Role::value, a[0]});
    case constant_null: {
      if (a.size() != 2 || !is(a[0], Role::type)) return false;
      auto const kind = ids[a[0]].type;
      if (
        ids[a[0]].storage
        || kind == std::to_underlying(type_void)
        || kind == std::to_underlying(type_function)
        || kind == std::to_underlying(type_image)
        || kind == std::to_underlying(type_sampler)
        || kind == std::to_underlying(type_sampled_image)
      )
        return false;
      return define(a[1], {Role::value, a[0]});
    }
    default: return false;
    }
  }

  auto storage(View a) -> bool {
    if (
      a.size() < 3
      || !is(a[0], Role::type)
      || a[2] > std::to_underlying(Storage::local)
      || ids[a[0]].storage != a[2] + 1
    )
      return false;
    if (inside) {
      if (
        !variables
        || !block
        || terminated
        || a[2] != std::to_underlying(Storage::local)
        || a.size() != 4
        || !is(a[3], Role::value)
        || ids[a[3]].type != ids[a[0]].type
      )
        return false;
    } else if (!advance(8) || a[2] == std::to_underlying(Storage::local)
               || (a.size() != 3 && !(a.size() == 4 && a[2] == std::to_underlying(Storage::private_data) && is(a[3], Role::value)
                                      && ids[a[3]].type == ids[a[0]].type)))
      return false;
    return define(a[1], {Role::address, ids[a[0]].type, a[2]});
  }

  auto operation(Op op, View a) -> bool {
    if (op == store)
      return a.size() == 2
          && is(a[0], Role::address)
          && is(a[1], Role::value)
          && ids[a[0]].type == ids[a[1]].type
          && (ids[a[0]].storage == std::to_underlying(Storage::local)
              || ids[a[0]].storage == std::to_underlying(Storage::output)
              || ids[a[0]].storage == std::to_underlying(Storage::private_data));
    if (a.size() < 3 || !is(a[0], Role::type)) return false;
    auto const args = a.subspan(2);
    if (op == access_chain) {
      if (
        (a.size() != 4 && a.size() != 5)
        || !is(a[2], Role::address)
        || !values(args.subspan(1))
        || ids[a[0]].storage != ids[a[2]].storage + 1
      )
        return false;
      return define(a[1], {Role::address, ids[a[0]].type, ids[a[2]].storage, block});
    }
    switch (op) {
    case load:
      if (a.size() != 3 || !is(a[2], Role::address) || ids[a[2]].type != a[0]) return false;
      break;
    case ext_inst:
      if (a.size() < 5 || a.size() > 7 || !is(a[2], Role::library) || !values(a.subspan(4))) return false;
      break;
    case shuffle:
      if (a.size() < 6 || a.size() > 8 || !values(args.first(2))) return false;
      break;
    case extract:
      if (a.size() != 4 || !is(a[2], Role::value) || a[3] >= 4) return false;
      break;
    case insert:
      if (a.size() != 5 || !values(args.first(2)) || a[4] >= 4) return false;
      break;
    case construct:
      if (a.size() < 4 || a.size() > 6 || !values(args)) return false;
      break;
    case sample_implicit:
    case sample_explicit:
      if (a.size() < 4 || !values(args.first(2)) || (op == sample_implicit && model != 4)) return false;
      if (a.size() == 4) {
        if (op != sample_implicit) return false;
      } else if (
        !((a.size() == 6 && a[4] == (op == sample_implicit ? 1u : 2u))
          || (a.size() == 7 && a[4] == 4 && op == sample_explicit)
          || (op == sample_implicit && ((a.size() == 6 && a[4] == 8) || (a.size() == 7 && a[4] == 9)))
          || (op == sample_explicit && ((a.size() == 7 && a[4] == 10) || (a.size() == 8 && a[4] == 12))))
        || !values(a.subspan(5))
      )
        return false;
      break;
    case ddx_fine  :
    case ddy_fine  :
    case ddx_coarse:
    case ddy_coarse:
      if (!derivative_control || model != 4) return false;
      [[fallthrough]];
    case query_levels:
    case to_uint     :
    case to_int      :
    case from_int    :
    case from_uint   :
    case bitcast     :
    case ineg        :
    case fneg        :
    case bit_not     :
    case ddx         :
    case ddy:
      if (a.size() != 3 || !values(args)) return false;
      break;
    case sampled_image:
    case query_size   :
    case iadd         :
    case fadd         :
    case imul         :
    case fmul         :
    case udiv         :
    case fdiv         :
    case umod         :
    case dot          :
    case ieq          :
    case ine          :
    case uge          :
    case sge          :
    case ult          :
    case slt          :
    case feq          :
    case fne          :
    case flt          :
    case fge          :
    case ushr         :
    case ishr         :
    case shl          :
    case bit_or       :
    case bit_xor      :
    case bit_and:
      if (a.size() != 4 || !values(args)) return false;
      break;
    case select:
      if (a.size() != 5 || !values(args)) return false;
      break;
    default: return false;
    }
    return define(a[1], {Role::value, a[0], 0, block});
  }

  auto code(Op op, View a) -> bool {
    if (op == function) {
      if (
        !advance(9)
        || inside
        || a.size() != 4
        || a[1] != entry
        || a[2]
        || !is(a[0], Role::type)
        || !is(a[3], Role::type)
        || ids[a[0]].type != std::to_underlying(type_void)
        || ids[a[3]].type != std::to_underlying(type_function)
      )
        return false;
      inside = true;
      return define(entry, {Role::entry});
    }
    if (!inside) return false;
    if (op == label) {
      if (a.size() != 1 || (block && !terminated) || !define(a[0], {Role::target})) return false;
      variables  = !block;
      block      = a[0];
      terminated = false;
      return true;
    }
    if (op == function_end) {
      if (!terminated || !a.empty()) return false;
      ended  = true;
      inside = false;
      return true;
    }
    if (!block || terminated) return false;
    variables = false;
    if (
      merge.has_value()
      && !(merge == selection_merge && op == switch_branch)
      && op != conditional
      && (merge != loop_merge || op != branch)
    )
      return false;
    merge.reset();
    switch (op) {
    case loop_merge:
    case selection_merge:
      if (a.size() != (op == loop_merge ? 3u : 2u) || a.back() != 0) return false;
      merge = op;
      targets.push_back(a[0]);
      if (op == loop_merge) targets.push_back(a[1]);
      return true;
    case branch:
      if (a.size() != 1) return false;
      targets.push_back(a[0]);
      break;
    case switch_branch: {
      if (
        a.size() < 2
        || a.size() % 2
        || !is(a[0], Role::value)
        || ids[ids[a[0]].type].type != std::to_underlying(type_int)
      )
        return false;
      std::set<Word> cases;
      targets.push_back(a[1]);
      for (std::size_t k{2}; k < a.size(); k += 2) {
        if (!cases.insert(a[k]).second) return false;
        targets.push_back(a[k + 1]);
      }
      break;
    }
    case conditional:
      if (a.size() != 3 || !is(a[0], Role::value) || ids[ids[a[0]].type].type != std::to_underlying(type_bool))
        return false;
      targets.push_back(a[1]);
      targets.push_back(a[2]);
      break;
    case kill:
    case ret :
    case unreachable:
      if (!a.empty() || (op == kill && model != 4)) return false;
      break;
    default: return operation(op, a);
    }
    terminated = true;
    return true;
  }

  auto check(Op op, View args) -> bool {
    if (op == variable) return storage(args);
    if (op == decorate || op == member_decorate || (op <= capability && op != ext_inst)) return preamble(op, args);
    if (op >= type_void && op <= constant_null) return declaration(op, args);
    return code(op, args);
  }

  [[nodiscard]] auto complete() const noexcept -> bool {
    if (!shader || !memory || !ended || (model == 4) != origin) return false;
    for (auto const target: targets)
      if (!is(target, Role::target)) return false;
    for (auto const id: annotations)
      if (!is(id, Role::type) && !is(id, Role::address)) return false;
    for (auto const& def: ids) {
      auto const io =
        def.role == Role::address
        && (def.storage == std::to_underlying(Storage::input) || def.storage == std::to_underlying(Storage::output));
      if (io != def.interface || io != def.decorated) return false;
      if (
        def.builtin != std::numeric_limits<Word>::max()
        && def.storage != std::to_underlying(def.builtin <= 1 || def.builtin == 22 ? Storage::output : Storage::input)
      )
        return false;
    }
    return true;
  }
};
}  // namespace

auto validate_spirv(std::span<std::uint32_t const> words) -> std::expected<void, ShaderError> {
  if (
    words.size() < 5
    || words[0] != spv::magic
    || words[1] != spv::version
    || !words[3]
    || words[3] > 0x3fffff
    || words[3] > words.size()
    || words[4]
  )
    return std::unexpected(ShaderError{TranslationError::invalid_spirv, 0, 0, "invalid SPIR-V header"});
  Verifier verifier;
  verifier.ids.resize(words[3]);
  for (std::size_t pos = 5; pos < words.size();) {
    auto const size = words[pos] >> 16u, op = words[pos] & 65535u;
    if (
      op > 255
      || !size
      || size > words.size() - pos
      || !verifier.check(static_cast<spv::Op>(op), words.subspan(pos + 1, size - 1))
    )
      return std::unexpected(
        ShaderError{TranslationError::invalid_spirv, pos, op, "invalid instruction, section, block or ID"}
      );
    pos += size;
  }
  if (!verifier.complete())
    return std::unexpected(
      ShaderError{TranslationError::invalid_spirv, words.size(), 0, "incomplete module, branch or interface"}
    );
  return {};
}

auto translate_dxbc(std::span<std::byte const> bytes) -> std::expected<SpirvModule, ShaderError> {
  auto module = detail::translate_builtin(bytes);
  if (module) {
    if (auto check = validate_spirv(module->words); !check) return std::unexpected(check.error());
  }
  return module;
}
}  // namespace engine::shader
