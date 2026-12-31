module dnc.engine.graphics.shader;
import std;
import dnc.engine.graphics.spirv;

namespace ranges = std::ranges;
namespace views = std::views;

namespace engine::shader {
namespace {
using spv::Op;
using spv::Storage;
using spv::Word;
using enum Op;
using enum Storage;
using Words = std::vector<Word>;
using View  = std::span<Word const>;
// D3D tokenized program format, SM 4.0 through 5.0 (no SM 5.1 register spaces).
enum class Dx : std::uint8_t {
  add_op                 = 0,
  and_op                 = 1,
  break_op               = 2,
  breakc_op              = 3,
  case_op                = 6,
  continue_op            = 7,
  continuec_op           = 8,
  default_op             = 10,
  deriv_rtx_op           = 11,
  deriv_rty_op           = 12,
  discard_op             = 13,
  div_op                 = 14,
  dp2_op                 = 15,
  dp3_op                 = 16,
  dp4_op                 = 17,
  else_op                = 18,
  endif_op               = 21,
  endloop_op             = 22,
  endswitch_op           = 23,
  eq_op                  = 24,
  exp_op                 = 25,
  frc_op                 = 26,
  ftoi_op                = 27,
  ftou_op                = 28,
  ge_op                  = 29,
  iadd_op                = 30,
  if_op                  = 31,
  ieq_op                 = 32,
  ige_op                 = 33,
  ilt_op                 = 34,
  imad_op                = 35,
  imax_op                = 36,
  imin_op                = 37,
  imul_op                = 38,
  ine_op                 = 39,
  ineg_op                = 40,
  ishl_op                = 41,
  ishr_op                = 42,
  itof_op                = 43,
  log_op                 = 47,
  loop_op                = 48,
  lt_op                  = 49,
  mad_op                 = 50,
  min_op                 = 51,
  max_op                 = 52,
  customdata_op          = 53,
  mov_op                 = 54,
  movc_op                = 55,
  mul_op                 = 56,
  ne_op                  = 57,
  nop_op                 = 58,
  not_op                 = 59,
  or_op                  = 60,
  resinfo_op             = 61,
  ret_op                 = 62,
  retc_op                = 63,
  round_ne_op            = 64,
  round_ni_op            = 65,
  round_pi_op            = 66,
  round_z_op             = 67,
  rsq_op                 = 68,
  sample_op              = 69,
  switch_op              = 76,
  sample_l_op            = 72,
  sample_d_op            = 73,
  sample_b_op            = 74,
  sqrt_op                = 75,
  sincos_op              = 77,
  udiv_op                = 78,
  ult_op                 = 79,
  uge_op                 = 80,
  umul_op                = 81,
  umad_op                = 82,
  umax_op                = 83,
  umin_op                = 84,
  ushr_op                = 85,
  utof_op                = 86,
  xor_op                 = 87,
  dcl_resource_op        = 88,
  dcl_constant_buffer_op = 89,
  dcl_sampler_op         = 90,
  dcl_input_op           = 95,
  dcl_input_sgv_op       = 96,
  dcl_input_siv_op       = 97,
  dcl_input_ps_op        = 98,
  dcl_input_ps_sgv_op    = 99,
  dcl_input_ps_siv_op    = 100,
  dcl_output_op          = 101,
  dcl_output_sgv_op      = 102,
  dcl_output_siv_op      = 103,
  dcl_temps_op           = 104,
  dcl_indexable_temp_op  = 105,
  dcl_global_flags_op    = 106,
  deriv_rtx_coarse_op    = 122,
  deriv_rtx_fine_op      = 123,
  deriv_rty_coarse_op    = 124,
  deriv_rty_fine_op      = 125,
  rcp_op                 = 129
};

using enum Dx;

[[nodiscard]] constexpr auto supported(Word value) noexcept -> bool {
  // Reserved slots and opcodes outside the translated subset must fail before reading operands.
  return value <= 129
      && (value < 107 || (value >= 122 && value <= 125) || value == 129)
      && (value < 91 || value > 94)
      && (value < 4 || value > 5)
      && value != 9
      && value != 19
      && value != 20
      && (value < 44 || value > 46)
      && value != 70
      && value != 71;
}

static_assert(
  supported(std::to_underlying(sample_l_op)) && supported(std::to_underlying(customdata_op)) && !supported(2047)
);

[[nodiscard]] constexpr auto control_mask(Dx op) noexcept -> Word {
  switch (op) {
  case breakc_op             :
  case continuec_op          :
  case discard_op            :
  case if_op                 :
  case retc_op               : return 0x40000u;
  case dcl_resource_op       : return 0xf800u;
  case dcl_sampler_op        :
  case dcl_input_ps_op       :
  case dcl_input_ps_sgv_op   :
  case dcl_input_ps_siv_op   : return 0x7800u;
  case dcl_global_flags_op   :
  case dcl_constant_buffer_op: return 0x800u;
  case resinfo_op            : return 0x1800u;
  case add_op                :
  case div_op                :
  case mul_op                :
  case mad_op                :
  case mov_op                :
  case movc_op               :
  case dp2_op                :
  case dp3_op                :
  case dp4_op                :
  case sample_op             :
  case sample_b_op           :
  case sample_d_op           :
  case sample_l_op           :
  case min_op                :
  case max_op                :
  case sincos_op             :
  case exp_op                :
  case log_op                :
  case round_ne_op           :
  case round_ni_op           :
  case round_pi_op           :
  case round_z_op            :
  case frc_op                :
  case sqrt_op               :
  case rsq_op                :
  case rcp_op                :
  case itof_op               :
  case utof_op               :
  case deriv_rtx_fine_op     :
  case deriv_rty_fine_op     :
  case deriv_rtx_coarse_op   :
  case deriv_rty_coarse_op   :
  case deriv_rtx_op          :
  case deriv_rty_op          : return 0x2000u;
  default                    : return 0;
  }
}

using Args = std::initializer_list<Word>;

auto append(Words& section, Op op, View args) -> void {
  section.push_back((static_cast<Word>(args.size() + 1) << 16u) | std::to_underlying(op));
  section.insert(section.end(), args.begin(), args.end());
}

auto put(Words& section, Op op, Args args) -> void { append(section, op, args); }

// IDs are allocated once, but declarations and decorations are emitted before the function.
struct Builder {
  Words annotations, types, body;
  Word  bound = 1;
  bool  derivative_control{};

  auto id() noexcept -> Word { return bound++; }

  auto declare(Op op, Args args) -> Word {
    auto const result = id();
    types.push_back((static_cast<Word>(args.size() + 2) << 16u) | std::to_underlying(op));
    types.push_back(result);
    types.insert(types.end(), args.begin(), args.end());
    return result;
  }

  Word const glsl = id(), main_id = id(), nothing = declare(type_void, {}),
             signature = declare(type_function, {nothing}), boolean = declare(type_bool, {}),
             u = declare(type_int, {32, 0}), i = declare(type_int, {32, 1}), f = declare(type_float, {32}),
             image = declare(type_image, {f, 1, 0, 0, 0, 1, 0}), sampler = declare(type_sampler, {}),
             combined = declare(type_sampled_image, {image});

  struct Cached {
    Word first, second, result;
  };

  std::vector<Cached>                 vectors, pointers;
  std::unordered_map<Word, Word>      numbers, literals;
  std::map<std::array<Word, 4>, Word> composites;

  auto vec(Word scalar, Word count = 4) -> Word {
    if (count == 1) return scalar;
    for (auto const& v: vectors)
      if (v.first == scalar && v.second == count) return v.result;
    auto const result = declare(type_vector, {scalar, count});
    vectors.push_back({scalar, count, result});
    return result;
  }

  auto ptr(Storage kind, Word type) -> Word {
    auto const storage = std::to_underlying(kind);
    for (auto const& p: pointers)
      if (p.first == storage && p.second == type) return p.result;
    auto const result = declare(type_pointer, {storage, type});
    pointers.push_back({storage, type, result});
    return result;
  }

  Word const raw = vec(u), floats = vec(f), ints = vec(i), flags = vec(boolean);

  auto emit(Word type, Op op, Args args) -> Word {
    auto const result = id();
    body.push_back((static_cast<Word>(args.size() + 3) << 16u) | std::to_underlying(op));
    body.push_back(type);
    body.push_back(result);
    body.insert(body.end(), args.begin(), args.end());
    return result;
  }

  auto number(Word value) -> Word {
    auto [it, inserted] = numbers.try_emplace(value, 0);
    if (!inserted) return it->second;
    auto const result = id();
    put(types, constant, {u, result, value});
    return it->second = result;
  }

  auto literal(Word value) -> Word {
    auto [it, inserted] = literals.try_emplace(value, 0);
    if (!inserted) return it->second;
    auto const x = number(value), result = id();
    put(types, constant_composite, {raw, result, x, x, x, x});
    return it->second = result;
  }

  auto composite(std::array<Word, 4> const& values) -> Word {
    if (values[0] == values[1] && values[0] == values[2] && values[0] == values[3]) return literal(values[0]);
    auto [it, inserted] = composites.try_emplace(values, 0);
    if (!inserted) return it->second;
    auto const result = id();
    put(
      types,
      constant_composite,
      {raw, result, number(values[0]), number(values[1]), number(values[2]), number(values[3])}
    );
    return it->second = result;
  }

  Word const zero = literal(0);

  auto splat(Word type, Word x) -> Word { return emit(type, construct, {x, x, x, x}); }

  auto cast(Word type, Word x) -> Word { return type == raw ? x : emit(type, bitcast, {x}); }

  auto bits(Word type, Word x) -> Word { return type == raw ? x : emit(raw, bitcast, {x}); }

  auto global(Storage storage, Word type) -> Word {
    auto const result = id();
    put(types, variable, {ptr(storage, type), result, std::to_underlying(storage)});
    return result;
  }

  auto finish(SpirvModule& result, Words const& interfaces, bool query) -> void {
    auto const pixel = result.stage == ShaderStage::pixel;
    auto&      words = result.words;
    words            = {spv::magic, spv::version, 0, bound, 0};
    put(words, capability, {1});
    if (query) put(words, capability, {50});
    if (derivative_control) put(words, capability, {51});  // DerivativeControl
    put(words, import_set, {glsl, 0x4c534c47, 0x6474732e, 0x3035342e, 0});
    put(words, memory_model, {0, 1});
    auto entry = Words{pixel ? 4u : 0u, main_id, 0x6e69616d, 0};
    entry.insert(entry.end(), interfaces.begin(), interfaces.end());
    append(words, entry_point, entry);
    if (pixel) put(words, execution_mode, {main_id, 7});
    if (ranges::any_of(result.interfaces, [](auto const& field) { return field.builtin == 22; }))
      put(words, execution_mode, {main_id, 12});
    for (auto const* part: {&annotations, &types, &body}) words.insert(words.end(), part->begin(), part->end());
  }
};

// Registers stay as uint4 until a typed operation consumes the bits. The low
// two bits of swizzle select the first lane. A destination mask preserves the rest.
struct Operand {
  Word kind{}, slot{}, index{}, mask{}, swizzle = 0xe4, modifier{}, relative{}, dimensions{};
  View immediate;
};

struct Block {
  Word        merge{}, otherwise{}, header{}, next{};
  std::size_t dispatch{};
  Words       cases{};
};

struct Buffer {
  Word var{}, count{};
};

struct Translator: Builder {
  SpirvModule result;
  ShaderError error;
  std::size_t offset{};
  Word        token{}, opcode{};
  View        rest;
  Words       inputs = Words(32), outputs = Words(33), temps, textures = Words(9), samplers = Words(14), interfaces;
  std::vector<Buffer> buffers = std::vector<Buffer>(2), arrays = std::vector<Buffer>(4096);
  std::vector<Block>  blocks;
  Buffer              immediate{};
  Word                sample_offset{};
  bool                started{}, terminated{}, query{};

  auto fail(std::string_view text, TranslationError code = TranslationError::malformed_dxbc) -> Word {
    if (error.message.empty()) error = {code, offset, opcode, std::string{text}};
    return 0;
  }

  auto unsupported(std::string_view text) -> Word { return fail(text, TranslationError::unsupported); }

  auto take() -> Word {
    if (rest.empty()) return fail("truncated instruction");
    auto const x = rest.front();
    rest         = rest.subspan(1);
    return x;
  }

  auto read_signature(View data, bool incoming) -> void {
    if (data.size() < 2 || data[1] != 8 || data[0] > (data.size() - 2) / 6 || data[0] > 128) {
      fail("invalid signature header");
      return;
    }
    auto const bytes = std::as_bytes(data);
    for (Word n = 0; n < data[0]; ++n) {
      auto const item = data.subspan(2 + n * 6, 6);
      if (
        item[0] < (2 + data[0] * 6) * 4
        || item[0] >= bytes.size()
        || (item[4] >= 32 && (incoming || item[4] != 0xffffffffu))
        || item[3] < 1
        || item[3] > 3
        || !(item[5] & 15u)
      ) {
        fail("invalid signature field");
        return;
      }
      ShaderInterface field;
      for (auto k = item[0]; k < bytes.size() && bytes[k] != std::byte{}; ++k) {
        if (k + 1 == bytes.size() || field.semantic.size() >= 255) {
          fail("unterminated semantic");
          return;
        }
        auto const ch   = static_cast<char>(bytes[k]);
        field.semantic += static_cast<char>(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
      }
      field.index        = item[1];
      field.reg          = item[4];
      field.mask         = item[5] & 15u;
      field.input        = incoming;
      field.type         = item[3] == 3 ? scalar_type::float_type
                         : item[3] == 2 ? scalar_type::int_type
                                        : scalar_type::uint_type;
      auto const  vertex = result.stage == ShaderStage::vertex;
      auto const& name   = field.semantic;
      if (name.empty() || (field.reg >= 32 && name != "SV_DEPTH")) {
        fail("empty semantic");
        return;
      }
      if (name == "SV_POSITION" && vertex != incoming && field.mask == 15 && item[3] == 3)
        field.builtin = vertex ? 0 : 15;
      else if (name == "SV_ISFRONTFACE" && !vertex && incoming && field.mask == 1) field.builtin = 17;
      else if (name == "SV_DEPTH" && !vertex && !incoming && field.mask == 1) {
        field.builtin = 22;
        field.reg     = 32;
      } else if (name == "SV_VERTEXID" && vertex && incoming && field.mask == 1 && item[3] == 1) field.builtin = 42;
      else if (
        (name == "SV_TARGET" && !vertex && !incoming && field.index < 8)
        || (name == "TEXCOORD" && vertex != incoming && field.index < 8)
      )
        field.location = field.index;
      else if (name.starts_with("SV_")) {
        unsupported("unsupported system semantic");
        return;
      } else if (vertex && incoming) field.location = field.reg;

      else if (name == "COLOR" && field.index < 4) field.location = 8 + field.index;
      else if (name == "FOG" && !field.index) field.location = 12;
      else if (vertex != incoming && field.reg < 19) field.location = 13 + field.reg;
      else {
        unsupported("unmapped varying semantic");
        return;
      }
      for (auto const& other: result.interfaces)
        if(other.input==incoming&&
       ((other.reg==field.reg&&(other.mask&field.mask))||(other.builtin==field.builtin&&other.location==field.location))){
          fail("overlapping signature");
          return;
        }
      auto const var     = global(incoming ? input : output, interface_type(field));
      auto const builtin = field.builtin != std::numeric_limits<std::uint32_t>::max();
      put(annotations, decorate, {var, builtin ? 11u : 30u, builtin ? field.builtin : field.location});
      if (!builtin && vertex != incoming && item[3] != 3) put(annotations, decorate, {var, 14});
      interfaces.push_back(var);
      result.interfaces.push_back(std::move(field));
    }
  }

  auto interface_type(ShaderInterface const& field) -> Word {
    if (field.builtin == 17) return boolean;
    auto const scalar = field.type == scalar_type::float_type ? f : field.type == scalar_type::int_type ? i : u;
    return vec(scalar, static_cast<Word>(std::popcount(field.mask)));
  }

  auto local_var() -> Word {
    auto const result_id = id();
    put(body, variable, {ptr(local, raw), result_id, std::to_underlying(local), zero});
    return result_id;
  }

  auto begin() -> void {
    started = true;
    put(body, function, {nothing, main_id, 0, signature});
    put(body, label, {id()});
    for (auto& temp: temps) temp = local_var();
    for (auto const& field: result.interfaces) {
      auto& reg = (field.input ? inputs : outputs)[field.reg];
      if (!reg) reg = local_var();
    }
    for (std::size_t n = 0; n < interfaces.size(); ++n) {
      auto const& field = result.interfaces[n];
      if (!field.input) continue;
      auto const count  = static_cast<Word>(std::popcount(field.mask));
      auto const value  = emit(interface_type(field), load, {interfaces[n]});
      auto const data   = field.builtin == 17 ? emit(u, select, {value, number(0xffffffffu), number(0)})
                        : field.type == scalar_type::uint_type ? value
                                                               : emit(vec(u, count), bitcast, {value});
      auto const var    = inputs[field.reg];
      auto       packed = emit(raw, load, {var});
      Word       index{};
      for (Word lane = 0; lane < 4; ++lane)
        if (field.mask & (1u << lane)) {
          auto const component = count == 1 ? data : emit(u, extract, {data, index++});
          packed               = emit(raw, insert, {component, packed, lane});
        }
      put(body, store, {var, packed});
    }
  }

  Word point_size{}, one{};

  auto return_outputs() -> void {
    if (point_size) put(body, store, {point_size, one});
    for (std::size_t n = 0; n < interfaces.size(); ++n) {
      auto const& field = result.interfaces[n];
      if (field.input) continue;
      auto const          value = emit(raw, load, {outputs[field.reg]});
      auto const          first = static_cast<Word>(std::countr_zero(field.mask));
      auto const          count = static_cast<Word>(std::popcount(field.mask));
      std::array<Word, 4> lanes{};
      Word                index{};
      for (Word lane{}; lane < 4; ++lane)
        if (field.mask & (1u << lane)) lanes[index++] = lane;
      auto const data = count == 1 ? emit(u, extract, {value, first})
                      : count == 2 ? emit(vec(u, 2), shuffle, {value, value, lanes[0], lanes[1]})
                      : count == 3 ? emit(vec(u, 3), shuffle, {value, value, lanes[0], lanes[1], lanes[2]})
                                   : value;
      put(
        body,
        store,
        {interfaces[n], field.type == scalar_type::uint_type ? data : emit(interface_type(field), bitcast, {data})}
      );
    }
    put(body, ret, {});
    terminated = true;
  }

  auto operand(bool nested = false) -> Operand {
    Operand    a;
    auto const t    = take();
    a.kind          = (t >> 12u) & 255u;
    a.dimensions    = (t >> 20u) & 3u;
    auto const size = t & 3u, mode = (t >> 2u) & 3u;
    if (size == 3 || mode == 3 || a.dimensions > 2) {
      fail("invalid operand");
      return a;
    }
    if (size == 2) {
      if (mode == 0) a.mask = (t >> 4u) & 15u;
      if (mode == 1) a.swizzle = (t >> 4u) & 255u;
      if (mode == 2) a.swizzle = ((t >> 4u) & 3u) * 85;
    }
    if (t >> 31u) {
      auto const ext = take();
      if ((ext & 63u) != 1 || (ext >> 8u)) unsupported("operand extension");
      a.modifier = (ext >> 6u) & 3u;
    }
    for (Word n = 0; n < a.dimensions; ++n) {
      auto const rep = (t >> (22 + 3 * n)) & 7u;
      if (rep != 0 && rep != 2 && rep != 3) {
        unsupported("index representation");
        return a;
      }
      if (rep != 2) (n ? a.index : a.slot) = take();
      if (rep) {
        if (nested || !started || (a.kind == 9 ? n != 0 : n != 1 || (a.kind != 8 && a.kind != 3))) {
          unsupported("relative operand");
          return a;
        }
        auto const idx    = operand(true);
        auto const source = read(idx, raw);
        a.relative        = emit(u, extract, {source, 0});
      }
    }
    if (a.kind == 4) {
      auto const count = size == 1 ? 1u : 4u;
      if ((size != 1 && size != 2) || rest.size() < count) {
        fail("bad immediate");
        return a;
      }
      a.immediate = rest.first(count);
      rest        = rest.subspan(count);
    }
    if (a.kind == 12 && !a.dimensions && size == 1 && result.stage == ShaderStage::pixel) {
      a.kind = 2;
      a.slot = 32;
      a.mask = 1;
      return a;
    }
    auto const dims = a.kind == 4 || a.kind == 13 ? 0u : a.kind == 8 || a.kind == 3 ? 2u : 1u;
    if (a.dimensions != dims) fail("wrong operand dimension");
    if ((a.kind == 0 || a.kind == 1 || a.kind == 2 || a.kind == 3 || a.kind == 8) && size != 2)
      fail("invalid register width");
    if (a.kind == 13 && t != 0xd000) fail("invalid null operand");
    return a;
  }

  auto bind(Word var, ResourceBinding descriptor) -> void {
    result.bindings.push_back(descriptor);
    put(annotations, decorate, {var, 34, 0});
    put(annotations, decorate, {var, 33, descriptor.binding});
  }

  auto declare_resource(Dx op) -> void {
    auto const a = operand();
    if (op == dcl_resource_op) {
      if (a.kind != 7 || a.slot >= textures.size() || textures[a.slot]) {
        fail("invalid texture slot");
        return;
      }
      if (((token >> 11u) & 31u) != 3 || take() != 0x5555) {
        unsupported("expected float Texture2D");
        return;
      }
      textures[a.slot] = global(uniform_constant, image);
      bind(textures[a.slot], {DescriptorKind::sampled_image, a.slot, 0, a.slot == 8 ? 24u : 2 + a.slot});
    } else if (op == dcl_sampler_op) {
      if (a.kind != 6 || a.slot >= samplers.size() || samplers[a.slot]) {
        fail("invalid sampler slot");
        return;
      }
      if ((token >> 11u) & 15u) {
        unsupported("sampler mode");
        return;
      }
      samplers[a.slot] = global(uniform_constant, sampler);
      bind(samplers[a.slot], {DescriptorKind::sampler, a.slot, 0, 10 + a.slot});
    } else {
      if (a.kind != 8 || a.slot >= buffers.size() || buffers[a.slot].var || !a.index || a.index > 4096) {
        fail("invalid cbuffer");
        return;
      }
      // DXBC has already lowered row/column layout and packing to 16-byte rows.
      auto const array = declare(type_array, {raw, number(a.index)}), block = declare(type_struct, {array});
      put(annotations, decorate, {array, 6, 16});
      put(annotations, decorate, {block, 2});
      put(annotations, member_decorate, {block, 0, 35, 0});
      auto const var  = global(uniform, block);
      buffers[a.slot] = {var, a.index};
      bind(var, {DescriptorKind::uniform_buffer, a.slot, 0, a.slot, 16 * a.index});
    }
  }

  auto declaration(Dx op) -> void {
    switch (op) {
    case dcl_resource_op       :
    case dcl_sampler_op        :
    case dcl_constant_buffer_op: declare_resource(op); return;
    case dcl_global_flags_op   : return;
    case dcl_temps_op          : {
      auto const count = take();
      if (!temps.empty() || !count || count > 4096) {
        fail("invalid temporary count");
        return;
      }
      temps.resize(count);
      return;
    }
    case dcl_indexable_temp_op: {
      auto const slot = take(), count = take(), components = take();
      if (slot >= arrays.size() || arrays[slot].var || !count || count > 4096 || !components || components > 4) {
        fail("invalid indexable temporary");
        return;
      }
      arrays[slot] = {global(private_data, declare(type_array, {raw, number(count)})), count};
      return;
    }
    default: break;
    }
    auto const a        = operand();
    auto const incoming = op < dcl_output_op;
    if (op != dcl_input_op && op != dcl_input_ps_op && op != dcl_output_op) {
      auto const system = take();
      if (system != 1 && system != 6 && system != 9) unsupported("unsupported system value");
    }
    if (a.kind != (incoming ? 1u : 2u) || !a.mask) {
      fail("invalid interface declaration");
      return;
    }
    auto mask = a.mask;
    for (std::size_t n = 0; n < interfaces.size(); ++n) {
      auto const& field = result.interfaces[n];
      if (field.input != incoming || field.reg != a.slot || !(mask & field.mask)) continue;
      mask &= ~field.mask;
      if (!incoming || result.stage != ShaderStage::pixel || field.builtin != std::numeric_limits<std::uint32_t>::max())
        continue;
      auto const mode = (token >> 11u) & 15u;
      if (mode == 1 && field.type == scalar_type::float_type) put(annotations, decorate, {interfaces[n], 14});
      if (mode == 4 || mode == 5) put(annotations, decorate, {interfaces[n], 13});
      if (mode == 3 || mode == 5) put(annotations, decorate, {interfaces[n], 16});
      if (mode < 1 || mode > 5) unsupported("interpolation mode");
    }
    if (mask) fail("declaration missing from signature");
  }

  auto address(Operand const& a) -> Word {
    if (a.kind == 9) {
      if (!immediate.var || (!a.relative && a.slot >= immediate.count)) return fail("invalid immediate buffer index");
      auto const index = a.relative ? emit(u, iadd, {a.relative, number(a.slot)}) : number(a.slot);
      return emit(ptr(private_data, raw), access_chain, {immediate.var, index});
    }
    if (a.kind == 3 || a.kind == 8) {
      auto const& list = a.kind == 3 ? arrays : buffers;
      if (a.slot >= list.size() || !list[a.slot].var || (!a.relative && a.index >= list[a.slot].count))
        return fail("invalid indexed register");
      auto const& b     = list[a.slot];
      auto const  index = a.relative ? emit(u, iadd, {a.relative, number(a.index)}) : number(a.index);
      return a.kind == 3 ? emit(ptr(private_data, raw), access_chain, {b.var, index})
                         : emit(ptr(uniform, raw), access_chain, {b.var, number(0), index});
    }
    if (a.kind > 2) return unsupported("register kind");
    auto const& list = a.kind == 0 ? temps : a.kind == 1 ? inputs : outputs;
    if (a.slot >= list.size() || !list[a.slot]) return fail("undeclared register");
    return list[a.slot];
  }

  auto permute(Word type, Word value, Word swizzle) -> Word {
    if (swizzle == 0xe4) return value;
    return emit(type, shuffle, {value, value, swizzle & 3u, (swizzle >> 2u) & 3u, (swizzle >> 4u) & 3u, swizzle >> 6u});
  }

  enum class RawModifier : std::uint8_t { reject, float_op, int_op };

  auto read(Operand const& a, Word type, RawModifier raw_mod = RawModifier::reject) -> Word {
    Word value{};
    if (a.mask) return fail("source needs swizzle or scalar selection");
    if (a.immediate.size() == 1) value = literal(a.immediate.front());
    else if (a.immediate.size() == 4)
      value = composite({a.immediate[0], a.immediate[1], a.immediate[2], a.immediate[3]});
    else value = emit(raw, load, {address(a)});
    auto actual = type;
    if (type == raw && a.modifier) {
      if (raw_mod == RawModifier::float_op) actual = floats;
      else if (raw_mod == RawModifier::int_op) actual = ints;
      else return unsupported("unsupported operand modifier");
    }
    value = cast(actual, permute(raw, value, a.swizzle));
    if (a.modifier & 2u) value = emit(actual, ext_inst, {glsl, actual == ints ? 5u : 4u, value});
    if (a.modifier & 1u) value = emit(actual, actual == ints ? ineg : fneg, {value});
    return actual == type ? value : bits(actual, value);
  }

  auto source(Word type, RawModifier raw_mod = RawModifier::reject) -> Word { return read(operand(), type, raw_mod); }

  auto write(Operand const& dest, Word type, Word value) -> void {
    if (dest.kind == 13) {
      fail("unexpected null destination");
      return;
    }
    if ((dest.kind != 0 && dest.kind != 2 && dest.kind != 3) || !dest.mask || dest.modifier) {
      fail("invalid destination");
      return;
    }
    if (token & 0x2000u) {
      auto const x = type == floats ? value : cast(floats, bits(type, value));
      value        = emit(floats, ext_inst, {glsl, 81, x, cast(floats, zero), cast(floats, literal(0x3f800000))});
      type         = floats;
    }
    auto const var = address(dest);
    value          = bits(type, value);
    if (dest.mask != 15) {
      auto const old = emit(raw, load, {var}), m = dest.mask;
      value = emit(raw, shuffle, {old, value, m & 1u ? 4u : 0u, m & 2u ? 5u : 1u, m & 4u ? 6u : 2u, m & 8u ? 7u : 3u});
    }
    put(body, store, {var, value});
  }

  auto xy(Word value) -> Word { return emit(vec(f, 2), shuffle, {value, value, 0, 1}); }

  auto texture(Dx op, Operand const& dest) -> void {
    auto const coords = source(op == resinfo_op ? raw : floats);
    auto const t      = operand();
    if (t.kind != 7 || t.slot >= textures.size() || !textures[t.slot]) {
      fail("texture not declared");
      return;
    }
    auto const img = emit(image, load, {textures[t.slot]});
    if (op == resinfo_op) {
      query           = true;
      auto const size = emit(vec(u, 2), query_size, {img, emit(u, extract, {coords, 0})});
      auto const dims = emit(raw, construct, {size, number(0), emit(u, query_levels, {img})});
      auto const mode = (token >> 11u) & 3u;
      if (mode > 2) {
        unsupported("resinfo return type");
        return;
      }
      auto const val = permute(raw, dims, t.swizzle);
      if (mode == 1) {
        auto converted  = emit(floats, from_uint, {dims});
        auto reciprocal = emit(floats, fdiv, {cast(floats, literal(0x3f800000)), converted});
        write(dest, floats, permute(floats, emit(floats, shuffle, {reciprocal, converted, 0, 1, 6, 7}), t.swizzle));
      } else if (mode == 2) write(dest, raw, val);
      else write(dest, floats, emit(floats, from_uint, {val}));
      return;
    }
    auto const s = operand();
    if (s.kind != 6 || s.slot >= samplers.size() || !samplers[s.slot]) {
      fail("sampler not declared");
      return;
    }
    auto const uv = xy(coords);
    if (result.stage == ShaderStage::vertex && (op == sample_op || op == sample_b_op)) {
      fail("implicit vertex derivatives");
      return;
    }
    Word lod{}, dx{}, dy{};
    if (op == sample_l_op || op == sample_b_op) lod = emit(f, extract, {source(floats), 0});
    if (op == sample_d_op) {
      dx = xy(source(floats));
      dy = xy(source(floats));
    }
    auto const pair  = emit(combined, sampled_image, {img, emit(sampler, load, {samplers[s.slot]})});
    auto const color = sample_offset
                       ? (op == sample_op     ? emit(floats, sample_implicit, {pair, uv, 8, sample_offset})
                          : op == sample_d_op ? emit(floats, sample_explicit, {pair, uv, 12, dx, dy, sample_offset})
                          : op == sample_l_op ? emit(floats, sample_explicit, {pair, uv, 10, lod, sample_offset})
                                              : emit(floats, sample_implicit, {pair, uv, 9, lod, sample_offset}))
                     : op == sample_op   ? emit(floats, sample_implicit, {pair, uv})
                     : op == sample_d_op ? emit(floats, sample_explicit, {pair, uv, 4, dx, dy})
                     : op == sample_l_op ? emit(floats, sample_explicit, {pair, uv, 2, lod})
                                         : emit(floats, sample_implicit, {pair, uv, 1, lod});
    write(dest, floats, permute(floats, color, t.swizzle));
  }

  auto go(Word target) -> void {
    if (!terminated) put(body, branch, {target});
    terminated = true;
  }

  auto mark(Word target) -> void {
    put(body, label, {target});
    terminated = false;
  }

  auto condition() -> Word {
    auto const x = emit(u, extract, {source(raw), 0});
    return emit(boolean, (token & (1u << 18u)) ? ine : ieq, {x, number(0)});
  }

  auto flow(Dx op) -> void {
    if (op == ret_op) {
      return_outputs();
      return;
    }
    if (op == switch_op) {
      auto const selector  = emit(u, extract, {source(raw), 0});
      auto&      selection = blocks.emplace_back();
      selection.merge      = id();
      put(body, selection_merge, {selection.merge, 0});
      selection.dispatch = body.size();
      selection.cases    = {selector, selection.merge};
      terminated         = true;
      return;
    }
    if (op == if_op) {
      auto const test = condition(), yes = id(), no = id(), merge = id();
      blocks.push_back({merge, no});
      put(body, selection_merge, {merge, 0});
      put(body, conditional, {test, yes, no});
      mark(yes);
      return;
    }
    if (op == loop_op) {
      auto const header = id(), start = id(), next = id(), merge = id();
      blocks.push_back({merge, 0, header, next});
      go(header);
      mark(header);
      put(body, loop_merge, {merge, next, 0});
      go(start);
      mark(start);
      return;
    }
    if (op == discard_op || op == retc_op) {
      if (op == discard_op && result.stage != ShaderStage::pixel) {
        fail("vertex discard");
        return;
      }
      auto const test = condition(), stop = id(), merge = id();
      put(body, selection_merge, {merge, 0});
      put(body, conditional, {test, stop, merge});
      mark(stop);
      if (op == discard_op) put(body, kill, {});
      else return_outputs();
      mark(merge);
      return;
    }
    if (blocks.empty()) {
      fail("unmatched control flow");
      return;
    }
    auto& block = blocks.back();
    if (op == case_op || op == default_op || op == endswitch_op) {
      if (!block.dispatch) {
        fail("case outside switch");
        return;
      }
      if (op == endswitch_op) {
        go(block.merge);
        Words dispatch;
        append(dispatch, switch_branch, block.cases);
        body.insert(body.begin() + static_cast<std::ptrdiff_t>(block.dispatch), dispatch.begin(), dispatch.end());
        mark(block.merge);
        blocks.pop_back();
        return;
      }
      auto const target = id();
      if (op == default_op) {
        if (block.cases[1] != block.merge) fail("duplicate default");
        block.cases[1] = target;
      } else {
        auto const value = operand();
        if (value.immediate.size() != 1 || block.cases.size() >= 65532) {
          fail("invalid switch case");
          return;
        }
        block.cases.push_back(value.immediate.front());
        block.cases.push_back(target);
      }
      go(target);
      mark(target);
      return;
    }
    if (op == endloop_op) {
      if (!block.header) {
        fail("expected endif");
        return;
      }
      go(block.next);
      mark(block.next);
      go(block.header);
      mark(block.merge);
      blocks.pop_back();
      return;
    }
    if (op == else_op || op == endif_op) {
      if (block.dispatch || block.header || (op == else_op && !block.otherwise)) {
        fail("unmatched else/endif");
        return;
      }
      go(block.merge);
      if (block.otherwise) {
        mark(block.otherwise);
        block.otherwise = 0;
      }
      if (op == endif_op) {
        go(block.merge);
        mark(block.merge);
        blocks.pop_back();
      }
      return;
    }
    for (auto const& loop: views::reverse(blocks)) {
      if (!loop.header && !(loop.dispatch && (op == break_op || op == breakc_op))) continue;
      auto const target = op == break_op || op == breakc_op ? loop.merge : loop.next;
      if (op == break_op || op == continue_op) go(target);
      else {
        auto const test = condition(), merge = id();
        put(body, selection_merge, {merge, 0});
        put(body, conditional, {test, target, merge});
        mark(merge);
      }
      return;
    }
    fail("loop control outside loop");
  }

  auto product(Dx op, Operand const& high) -> void {
    auto const low = operand();
    if (op == sincos_op) {
      auto const x = source(floats);
      if (high.kind != 13) write(high, floats, emit(floats, ext_inst, {glsl, 13, x}));
      if (low.kind != 13) write(low, floats, emit(floats, ext_inst, {glsl, 14, x}));
      return;
    }
    auto const type = op == imul_op ? ints : raw;
    auto const a = source(type), b = source(type);
    if (op == udiv_op) {
      if (high.kind != 13) write(high, raw, emit(raw, udiv, {a, b}));
      if (low.kind != 13) write(low, raw, emit(raw, umod, {a, b}));
    } else {
      if (high.kind != 13) {
        unsupported("high half of integer multiply");
        return;
      }
      write(low, type, emit(type, imul, {a, b}));
    }
  }

  auto arithmetic(Dx op) -> void {
    auto const dest = operand();
    switch (op) {
    case sample_op  :
    case sample_l_op:
    case sample_b_op:
    case sample_d_op:
    case resinfo_op : texture(op, dest); return;
    case sincos_op  :
    case imul_op    :
    case umul_op    :
    case udiv_op    : product(op, dest); return;
    case mov_op     : write(dest, raw, source(raw, RawModifier::float_op)); return;
    case movc_op    : {
      auto const cond = emit(flags, ine, {source(raw, RawModifier::float_op), zero});
      auto const a = source(raw, RawModifier::float_op), b = source(raw, RawModifier::float_op);
      write(dest, raw, emit(raw, select, {cond, a, b}));
      return;
    }
    case mad_op :
    case imad_op:
    case umad_op: {
      auto const fp   = op == mad_op;
      auto const type = fp ? floats : op == imad_op ? ints : raw;
      auto const a = source(type), b = source(type), c = source(type);
      write(dest, type, emit(type, fp ? fadd : iadd, {emit(type, fp ? fmul : imul, {a, b}), c}));
      return;
    }
    case dp2_op:
    case dp3_op:
    case dp4_op: {
      auto const part = [&](Word value) {
        return op == dp2_op ? xy(value) : op == dp3_op ? emit(vec(f, 3), shuffle, {value, value, 0, 1, 2}) : value;
      };
      auto const a = part(source(floats)), b = part(source(floats));
      write(dest, floats, splat(floats, emit(f, dot, {a, b})));
      return;
    }
    case rcp_op: write(dest, floats, emit(floats, fdiv, {cast(floats, literal(0x3f800000)), source(floats)})); return;
    default    : break;
    }
    enum class Kind : std::uint8_t { fp, si, ui, mask };
    using enum Kind;

    struct Rule {
      Dx   code;
      Kind in, out;
      Op   operation;
      Word extension{};
      bool unary{};
    };

    static constexpr auto rules = std::to_array<Rule>({
      {add_op, fp, fp, fadd},
      {div_op, fp, fp, fdiv},
      {mul_op, fp, fp, fmul},
      {iadd_op, si, si, iadd},
      {and_op, ui, ui, bit_and},
      {or_op, ui, ui, bit_or},
      {xor_op, ui, ui, bit_xor},
      {not_op, ui, ui, bit_not, 0, true},
      {ishl_op, ui, ui, shl},
      {ishr_op, si, si, ishr},
      {ushr_op, ui, ui, ushr},
      {ineg_op, si, si, ineg, 0, true},
      {eq_op, fp, mask, feq},
      {ne_op, fp, mask, fne},
      {ge_op, fp, mask, fge},
      {lt_op, fp, mask, flt},
      {ieq_op, ui, mask, ieq},
      {ine_op, ui, mask, ine},
      {ige_op, si, mask, sge},
      {ilt_op, si, mask, slt},
      {uge_op, ui, mask, uge},
      {ult_op, ui, mask, ult},
      {ftoi_op, fp, si, to_int, 0, true},
      {ftou_op, fp, ui, to_uint, 0, true},
      {itof_op, si, fp, from_int, 0, true},
      {utof_op, ui, fp, from_uint, 0, true},
      {deriv_rtx_fine_op, fp, fp, ddx_fine, 0, true},
      {deriv_rty_fine_op, fp, fp, ddy_fine, 0, true},
      {deriv_rtx_coarse_op, fp, fp, ddx_coarse, 0, true},
      {deriv_rty_coarse_op, fp, fp, ddy_coarse, 0, true},
      {deriv_rtx_op, fp, fp, ddx, 0, true},
      {deriv_rty_op, fp, fp, ddy, 0, true},
      {min_op, fp, fp, ext_inst, 79},
      {max_op, fp, fp, ext_inst, 80},
      {imin_op, si, si, ext_inst, 39},
      {imax_op, si, si, ext_inst, 42},
      {umin_op, ui, ui, ext_inst, 38},
      {umax_op, ui, ui, ext_inst, 41},
      {round_ne_op, fp, fp, ext_inst, 2, true},
      {round_ni_op, fp, fp, ext_inst, 8, true},
      {round_pi_op, fp, fp, ext_inst, 9, true},
      {round_z_op, fp, fp, ext_inst, 3, true},
      {frc_op, fp, fp, ext_inst, 10, true},
      {exp_op, fp, fp, ext_inst, 29, true},
      {log_op, fp, fp, ext_inst, 30, true},
      {sqrt_op, fp, fp, ext_inst, 31, true},
      {rsq_op, fp, fp, ext_inst, 32, true}
    });
    auto const            type  = [&](Kind k) { return k == fp ? floats : k == si ? ints : k == mask ? flags : raw; };
    for (auto const& rule: rules) {
      if (rule.code != op) continue;
      bool const controlled = op >= deriv_rtx_coarse_op && op <= deriv_rty_fine_op;
      derivative_control   |= controlled;
      if ((controlled || op == deriv_rtx_op || op == deriv_rty_op) && result.stage != ShaderStage::pixel) {
        fail("vertex derivatives");
        return;
      }
      auto const int_raw =
        op == and_op || op == or_op || op == xor_op || op == not_op || op == ishl_op || op == ieq_op || op == ine_op;
      auto const raw_mod = int_raw ? RawModifier::int_op : RawModifier::reject;
      auto const src = type(rule.in), dst = type(rule.out), a = source(src, raw_mod);
      auto       b = rule.unary ? 0u : source(src, raw_mod);
      if (op == ishl_op || op == ishr_op || op == ushr_op) b = emit(src, bit_and, {b, cast(src, literal(31))});
      auto const value = rule.extension
                         ? (rule.unary ? emit(dst, ext_inst, {glsl, rule.extension, a})
                                       : emit(dst, ext_inst, {glsl, rule.extension, a, b}))
                         : (rule.unary ? emit(dst, rule.operation, {a}) : emit(dst, rule.operation, {a, b}));
      if (rule.out == mask)
        write(dest, raw, emit(raw, select, {value, literal(std::numeric_limits<std::uint32_t>::max()), zero}));
      else write(dest, dst, value);
      return;
    }
    unsupported("unimplemented DXBC opcode");
  }

  auto instruction() -> void {
    auto const op = static_cast<Dx>(opcode);
    if ((token & 0x00fff800u) & ~control_mask(op)) {
      unsupported("unsupported instruction controls");
      return;
    }
    sample_offset = 0;
    auto ext      = token;
    while (ext >> 31u) {
      ext             = take();
      auto const info = ext & 0x7fffffffu;
      if ((info & 63u) == 1 && !(info & 0x7ffe0000u) && op >= sample_op && op <= sample_b_op) {
        auto component = [&](Word shift) {
          auto const component_id = id();
          auto const value        = ((info >> shift) & 15u) ^ 8u;
          put(types, constant, {i, component_id, value - 8u});
          return component_id;
        };
        sample_offset = id();
        put(types, constant_composite, {vec(i, 2), sample_offset, component(9), component(13)});
        continue;
      }
      if (info != 0xc2 && info != 0x155543) {
        unsupported("instruction extension");
        return;
      }
    }
    if ((opcode >= 95 && opcode <= 106) || (opcode >= 88 && opcode <= 90)) {
      if (started) fail("late declaration");
      else declaration(op);
      return;
    }
    if (!started) begin();
    if (
      terminated
      && op != case_op
      && op != default_op
      && op != endswitch_op
      && op != else_op
      && op != endif_op
      && op != endloop_op
    ) {
      fail("instruction after terminator");
      return;
    }
    switch (op) {
    case nop_op      : return;
    case switch_op   :
    case case_op     :
    case default_op  :
    case endswitch_op:
    case loop_op     :
    case endloop_op  :
    case break_op    :
    case breakc_op   :
    case continue_op :
    case continuec_op:
    case if_op       :
    case else_op     :
    case endif_op    :
    case ret_op      :
    case retc_op     :
    case discard_op  : flow(op); return;
    default          : arithmetic(op); return;
    }
  }

  auto translate(View data) -> void {
    if (
      data.size() < 8
      || data[0] != 0x43425844
      || data[5] != 1
      || data[6] != data.size_bytes()
      || data[7] > data.size() - 8
      || data[7] > 256
    ) {
      fail("invalid DXBC header");
      return;
    }
    View  code, incoming, outgoing;
    Words ends;
    for (auto const start: data.subspan(8, data[7])) {
      if (start % 4 || start / 4 < 8 + data[7] || start / 4 > data.size() - 2) {
        fail("invalid chunk offset");
        return;
      }
      auto const chunk = data.subspan(start / 4);
      if (chunk[1] % 4 || chunk[1] / 4 > chunk.size() - 2) {
        fail("invalid chunk size");
        return;
      }
      auto const end = start + 8 + chunk[1];
      for (std::size_t n = 0; n < ends.size(); n += 2)
        if (start < ends[n + 1] && end > ends[n]) {
          fail("overlapping chunks");
          return;
        }
      ends.push_back(start);
      ends.push_back(end);
      auto const tag  = chunk[0];
      auto*      part = tag == 0x4e475349                      ? &incoming
                      : tag == 0x4e47534f                      ? &outgoing
                      : tag == 0x58454853 || tag == 0x52444853 ? &code
                                                               : nullptr;
      if (!part) continue;
      if (!part->empty() || !chunk[1]) {
        fail("duplicate or empty chunk");
        return;
      }
      *part = chunk.subspan(2, chunk[1] / 4);
    }
    if (code.size() < 3 || code[1] != code.size()) {
      fail("missing or truncated shader");
      return;
    }
    auto const model = code[0] & 65535u;
    if (code[0] >> 16u > 1 || (model != 0x50 && model != 0x40 && model != 0x41)) {
      unsupported("expected SM4/5 vertex or pixel shader");
      return;
    }
    result.stage = code[0] >> 16u ? ShaderStage::vertex : ShaderStage::pixel;
    read_signature(incoming, true);
    read_signature(outgoing, false);
    if (result.stage == ShaderStage::vertex) {
      point_size = global(output, f);
      put(annotations, decorate, {point_size, 11, 1});
      one = id();
      put(types, constant, {f, one, 0x3f800000});
    }
    if (!error.message.empty()) return;
    for (std::size_t pos = 2; pos < code.size();) {
      offset = static_cast<std::size_t>(code.data() - data.data()) + pos;
      token  = code[pos];
      opcode = token & 2047u;
      if (opcode == std::to_underlying(customdata_op)) {
        if (token >> 11u != 3 || started || immediate.var || pos + 2 > code.size()) {
          unsupported("unexpected custom data");
          return;
        }
        auto const length = code[pos + 1];
        if (length < 6 || length > code.size() - pos || (length - 2) % 4 || length > 16386) {
          fail("invalid immediate constant buffer");
          return;
        }
        immediate.count    = (length - 2) / 4;
        auto const type    = declare(type_array, {raw, number(immediate.count)});
        auto const initial = id();
        Words      values{type, initial};
        for (auto j = pos + 2; j < pos + length; j += 4)
          values.push_back(composite({code[j], code[j + 1], code[j + 2], code[j + 3]}));
        append(types, constant_composite, values);
        immediate.var = id();
        put(types, variable, {ptr(private_data, type), immediate.var, std::to_underlying(private_data), initial});
        result.opcodes.push_back(opcode);
        pos += length;
        continue;
      }
      auto const size = (token >> 24u) & 127u;
      if (!supported(opcode) || (model < 0x50 && (opcode >= 122 && opcode <= 125))) {
        unsupported("unimplemented DXBC opcode");
        return;
      }
      if (!size || size > code.size() - pos) {
        fail("invalid instruction length");
        return;
      }
      rest = code.subspan(pos + 1, size - 1);
      result.opcodes.push_back(opcode);
      instruction();
      if (!error.message.empty()) return;
      if (!rest.empty()) {
        fail("trailing operand data");
        return;
      }
      if (bound >= 0x3ffff0) {
        unsupported("shader too large");
        return;
      }
      pos += size;
    }
    if (!blocks.empty() || !terminated) {
      fail("unterminated shader");
      return;
    }
    put(body, function_end, {});
    if (point_size) interfaces.push_back(point_size);
    finish(result, interfaces, query);
  }
};
}  // namespace

auto detail::translate_builtin(std::span<std::byte const> bytes) -> std::expected<SpirvModule, ShaderError> {
  if (bytes.empty() || bytes.size() % 4 || bytes.size() > std::size_t{16} * 1024 * 1024)
    return std::unexpected(ShaderError{TranslationError::malformed_dxbc, 0, 0, "invalid DXBC size"});
  auto data = Words(bytes.size() / 4);
  ranges::copy(bytes, std::as_writable_bytes(std::span(data)).begin());
  Translator translator;
  translator.translate(data);
  if (!translator.error.message.empty()) return std::unexpected(std::move(translator.error));
  return std::move(translator.result);
}
}  // namespace engine::shader
