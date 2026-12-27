module;
#include <version>
#include <initguid.h>

// Use the SDK's C wrappers for reflection and blob ownership.
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <windows.h>

module dnc.engine.graphics.shader;
import std;

namespace engine::shader {
namespace {
template<class value_type>
using result        = std::expected<value_type, std::string>;
using status        = result<void>;
using view          = std::string_view;
using index         = std::size_t;
constexpr auto none = view::npos;

template<class object_type>
struct Com {
  object_type* ptr{};
  Com()                              = default;
  Com(Com&&)                         = delete;
  auto operator=(Com&&) -> Com&      = delete;
  Com(Com const&)                    = delete;
  auto operator=(Com const&) -> Com& = delete;

  ~Com() {
    if (ptr) ptr->lpVtbl->Release(ptr);
  }
};

constexpr auto identifier(char c) noexcept -> bool {
  return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

auto digit(char c) -> bool { return c >= '0' && c <= '9'; }

auto lower(view word) -> std::string {
  std::string text(word);
  for (auto& c: text)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
  return text;
}

struct Token {
  view  text;
  index close{};
};

struct Tokens {
  std::vector<Token> data;

  auto operator[](index i) const -> view { return i < data.size() ? data[i].text : view{}; }

  auto close(index i) const -> index { return i < data.size() ? data[i].close : none; }

  auto lex(view source) -> status {
    std::vector<index> stack;
    if (source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);
    for (index i = 0; i < source.size();) {
      auto const start = i;
      auto const c     = source[i++];
      auto       peek  = [&]() { return i < source.size() ? source[i] : '\0'; };
      if (c == ' ' || (c >= '\t' && c <= '\r')) continue;
      if (c == '/' && peek() == '/') {
        i = source.find_first_of("\r\n", i);
        continue;
      }
      if (c == '/' && peek() == '*') {
        auto const end = source.find("*/", i + 1);
        if (end == none) return std::unexpected("Unclosed block comment");
        i = end + 2;
        continue;
      }
      if (c == '"' || c == '\'') {
        while (i < source.size() && peek() != c) {
          if (peek() == '\\') ++i;
          ++i;
        }
        if (i >= source.size()) return std::unexpected("Unclosed string");
        ++i;
      } else if (identifier(c)) {
        while (identifier(peek()) || digit(peek())) ++i;
      } else if (digit(c) || (c == '.' && digit(peek()))) {
        while (identifier(peek()) || digit(peek()) || peek() == '.') {
          auto const part = source[i++];
          if ((part == 'e' || part == 'E') && (peek() == '+' || peek() == '-')) ++i;
        }
      } else if (view("({[").find(c) != none) stack.push_back(data.size());
      else if (auto const kind = view(")}]").find(c); kind != none) {
        if (stack.empty() || data[stack.back()].text.front() != view("({[")[kind])
          return std::unexpected("Unmatched delimiter");
        data[stack.back()].close = data.size();
        stack.pop_back();
      } else if (
        (peek() == '=' && view("<>=!+-*/%&|^").find(c) != none) || (c == peek() && view("+-&|<>").find(c) != none)
      )
        ++i;
      else if (!c) return std::unexpected("Embedded NUL");
      data.push_back({source.substr(start, i - start), data.size()});
    }
    if (!stack.empty()) return std::unexpected("Missing closing delimiter");
    return {};
  }

  auto join(index begin, index end) const -> std::string {
    std::string text;
    for (auto i = begin; i < end; ++i) {
      text += data[i].text;
      text += ' ';
    }
    return text;
  }
};

struct Entry {
  std::string              name;
  std::vector<std::string> arguments;
};

struct StagePair {
  std::string name;
  Entry       vs, ps;
};

struct Group {
  std::string            name;
  std::vector<StagePair> passes;
};

struct Resource {
  std::string name, texture;
  int         slot{-1};
  Sampler     sampler;
};

struct Range {
  index begin, end;
};

template<class... parts>
auto append(std::string& target, parts const&... fragments) -> void {
  (target.append(fragments), ...);
}

struct Compiler {
  Diagnostics*                              diagnostics{};
  Tokens                                    tokens;
  std::string                               constants, globals, resources;
  std::map<view, std::string>               semantics;
  std::map<index, std::string>              instance_fields;
  std::vector<Resource>                     samplers;
  std::vector<std::string>                  textures;
  std::vector<Group>                        groups;
  std::map<std::string, Range, std::less<>> functions, structures;
  std::vector<Range>                        body;
  Program                                   program;

  auto arguments(index open) -> std::vector<Range> {
    std::vector<Range> args;
    auto const         end   = tokens.close(open);
    auto               start = open + 1;
    for (auto i = start; i < end; i = tokens.close(i) + 1) {
      if (tokens[i] == ",") {
        args.push_back({start, i});
        start = i + 1;
      }
    }
    if (start < end) args.push_back({start, end});
    return args;
  }

  auto technique(index start, index end) -> status {
    Group group{std::string(tokens[start]), {}};
    for (auto i = start + 2; i < end;) {
      if (tokens[i] == ";") {
        ++i;
        continue;
      }
      if (tokens[i++] != "pass") return std::unexpected("Expected pass");
      StagePair stage{};
      if (tokens[i] != "{") stage.name = tokens[i++];
      if (tokens[i] != "{") return std::unexpected("Expected pass body");
      auto const stop = tokens.close(i);
      for (++i; i < stop;) {
        if (tokens[i] == ";") {
          ++i;
          continue;
        }
        auto const name   = lower(tokens[i]);
        bool const vertex = name == "vertexshader";
        if (!vertex && name != "pixelshader") return std::unexpected("Unsupported pass state: " + name);
        if (i + 5 >= stop || tokens[i + 1] != "=" || lower(tokens[i + 2]) != "compile" || tokens[i + 5] != "(")
          return std::unexpected("Invalid compile statement");
        auto const profile = lower(tokens[i + 3]);
        if (vertex ? (profile != "vs_2_0" && profile != "vs_3_0") : (profile != "ps_2_0" && profile != "ps_3_0"))
          return std::unexpected("Unsupported shader profile");
        auto& entry = vertex ? stage.vs : stage.ps;
        if (!entry.name.empty()) return std::unexpected("Duplicate stage");
        entry.name = tokens[i + 4];
        for (auto arg: arguments(i + 5)) entry.arguments.push_back(tokens.join(arg.begin, arg.end));
        i = tokens.close(i + 5) + 1;
        if (tokens[i++] != ";") return std::unexpected("Missing compile terminator");
      }
      if (stage.vs.name.empty() && stage.ps.name.empty()) return std::unexpected("Empty pass");
      group.passes.push_back(std::move(stage));
      ++i;
    }
    if (group.passes.empty()) return std::unexpected("Empty technique");
    groups.push_back(std::move(group));
    return {};
  }

  auto sampler(index start, index end) -> status {
    Resource value{std::string(tokens[start + 1]), {}, -1, {}};
    for (auto i = start + 2; i < end; ++i) {
      auto const key = lower(tokens[i]);
      if (key == "register") {
        auto const reg = lower(tokens[i + 2]);
        if (
          tokens[i + 1] != "("
          || tokens[i + 3] != ")"
          || reg.size() != 2
          || reg[0] != 's'
          || reg[1] < '0'
          || reg[1] > '7'
        )
          return std::unexpected("Invalid sampler register");
        value.slot = reg[1] - '0';
        i         += 3;
      } else if (tokens[i + 1] == "=" && key != "sampler_state") {
        auto const setting = lower(tokens[i + 2]);
        if (key == "texture") {
          if ((setting != "<" && setting != "(") || tokens[i + 4] != (setting == "<" ? ">" : ")"))
            return std::unexpected("Invalid texture binding");
          value.texture = tokens[i + 3];
        } else if (key == "addressu" || key == "addressv") {
          auto& address = key == "addressu" ? value.sampler.u : value.sampler.v;
          if (setting == "wrap" || setting == "1") address = address_mode::wrap;
          else if (setting == "mirror" || setting == "2") address = address_mode::mirror;
          else if (setting == "clamp" || setting == "3") address = address_mode::clamp;
          else return std::unexpected("Unsupported address mode");
        } else if (key == "minfilter" || key == "magfilter" || key == "mipfilter") {
          if (setting != "linear" && setting != "point" && setting != "none")
            return std::unexpected("Unsupported filter");
          if (key == "minfilter") value.sampler.min_linear = setting == "linear";
          if (key == "magfilter") value.sampler.mag_linear = setting == "linear";
          if (key == "mipfilter") {
            value.sampler.mip_enabled = setting != "none";
            value.sampler.mip_linear  = setting == "linear";
          }
        }
      }
    }
    samplers.push_back(std::move(value));
    return {};
  }

  auto slots() -> status {
    std::array<bool, 8> occupied{};
    for (auto const& s: samplers)
      if (s.slot >= 0) {
        auto& used = occupied[static_cast<index>(s.slot)];
        if (used) return std::unexpected("Duplicate sampler register");
        used = true;
      }
    for (auto& s: samplers) {
      if (s.slot < 0) {
        auto it = std::ranges::find(occupied, false);
        if (it == occupied.end()) return std::unexpected("More than eight samplers");
        *it    = true;
        s.slot = static_cast<int>(it - occupied.begin());
      }
      if (s.texture.empty()) s.texture = s.name;
      else if (std::ranges::find(textures, s.texture) == textures.end())
        return std::unexpected("Undeclared texture: " + s.texture);
      program.samplers[static_cast<index>(s.slot)] = s.sampler;
      auto const n                                 = std::to_string(s.slot);
      append(
        resources,
        "Texture2D dnc_texture",
        n,
        " : register(t",
        n,
        "); SamplerState dnc_sampler",
        n,
        " : register(s",
        n,
        ");\n"
      );
    }
    return {};
  }

  auto parse() -> status {
    for (index i = 0; i < tokens.data.size();) {
      if (tokens[i] == ";") {
        ++i;
        continue;
      }
      auto const start = i;
      auto const kind  = lower(tokens[i]);
      if (kind == "technique" || kind == "struct") {
        if (tokens[i + 2] != "{" || tokens[i + 1].empty() || !identifier(tokens[i + 1][0]))
          return std::unexpected("Missing name or body");
        auto const end = tokens.close(i + 2);
        if (kind == "technique") {
          if (auto ok = technique(i + 1, end); !ok) return ok;
        } else {
          structures.emplace(std::string(tokens[i + 1]), Range{i + 3, end});
          body.push_back({i, end + 1});
        }
        i = end + 1;
        continue;
      }
      auto fn_type = i;
      while (fn_type < tokens.data.size() && (lower(tokens[fn_type]) == "static" || lower(tokens[fn_type]) == "inline"))
        ++fn_type;
      if (
        fn_type + 2 < tokens.data.size()
        && !tokens[fn_type].empty()
        && identifier(tokens[fn_type][0])
        && !tokens[fn_type + 1].empty()
        && identifier(tokens[fn_type + 1][0])
        && tokens[fn_type + 2] == "("
      ) {
        auto const close = tokens.close(fn_type + 2);
        auto const brace = close + (tokens[close + 1] == ":" ? 3 : 1);
        if (tokens[brace] == ";") {
          body.push_back({start, brace + 1});
          i = brace + 1;
          continue;
        }
        if (tokens[brace] != "{") return std::unexpected("Missing function body");
        auto const end = tokens.close(brace) + 1;
        functions.emplace(std::string(tokens[fn_type + 1]), Range{fn_type, end});
        body.push_back({start, end});
        i = end;
        continue;
      }
      while (i < tokens.data.size() && tokens[i] != ";") i = tokens.close(i) + 1;
      if (i == tokens.data.size() || i <= start + 1) return std::unexpected("Malformed global declaration");
      auto decl_start = start;
      auto decl_kind  = kind;
      if (decl_kind == "uniform") {
        ++decl_start;
        if (decl_start + 1 >= i) return std::unexpected("Malformed global declaration");
        decl_kind = lower(tokens[decl_start]);
      }
      if (decl_kind == "sampler" || decl_kind == "sampler2d") {
        if (auto ok = sampler(decl_start, i); !ok) return ok;
      } else if (decl_kind == "texture" || decl_kind == "texture2d") textures.emplace_back(tokens[decl_start + 1]);
      else if (decl_kind == "static" || decl_kind == "const")
        globals += (decl_kind == "const" ? "static " : "") + tokens.join(decl_start, i + 1) + "\n";
      else {
        bool seen_assign{};
        bool seen_colon{};
        view var_name{};
        int  depth{};
        for (auto k = decl_start; k < i; ++k) {
          auto const tok = tokens[k];
          if (tok == "(" || tok == "[" || tok == "{") ++depth;
          else if (tok == ")" || tok == "]" || tok == "}") --depth;
          else if (!depth) {
            if (tok == "=") seen_assign = true;
            else if (tok == ",") {
              seen_assign = false;
              seen_colon  = false;
              var_name    = {};
            } else if (!seen_assign && tok == ":") {
              seen_colon = true;
              if (k + 2 < i && lower(tokens[k + 1]) == "register" && tokens[k + 2] == "(") k = tokens.close(k + 2);
              else if (k + 1 < i) {
                auto semantic{std::string{tokens[k + 1]}};
                for (auto& c: semantic)
                  if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                if (!var_name.empty()) semantics.emplace(var_name, std::move(semantic));
                ++k;
              }
              continue;
            } else if (!seen_assign && !seen_colon && identifier(tok.front())) {
              var_name = tok;
            }
          }
          constants += tok;
          constants += ' ';
        }
        constants += ";\n";
      }
      ++i;
    }
    if (groups.empty()) return std::unexpected("No techniques");
    // Draws are submitted one instance at a time. Lower the second vertex
    // stream to per-draw constants, with one shared layout for VS and PS.
    for (auto const& [name, fields]: structures) {
      std::map<index, std::string> attributes;
      for (auto k = fields.begin; k + 4 < fields.end; ++k) {
        if (tokens[k] != "float4" || tokens[k + 2] != ":" || tokens[k + 4] != ";") continue;
        auto const semantic = lower(tokens[k + 3]);
        if (semantic == "color1") attributes[k] = "i_color";
        if (semantic == "texcoord1") attributes[k] = "i_xyz_pos_x_scale";
        if (semantic == "texcoord2") attributes[k] = "i_yz_scale_xy_ang";
        if (semantic == "texcoord3") attributes[k] = "i_z_ang_extra";
      }
      if (attributes.size() != 4) continue;
      bool input{};
      for (auto const& group: groups)
        for (auto const& stage: group.passes)
          if (auto it = functions.find(stage.vs.name); it != functions.end())
            for (auto arg: arguments(it->second.begin + 2))
              if (tokens[arg.begin] == name || (tokens[arg.begin] == "in" && tokens[arg.begin + 1] == name)) input = true;
      if (input) instance_fields.merge(attributes);
    }
    if (!instance_fields.empty())
      constants += "float4 i_color, i_xyz_pos_x_scale, i_yz_scale_xy_ang, i_z_ang_extra;\n";
    return slots();
  }

  auto translate(Entry const& entry, bool vertex, bool standalone) -> result<std::string> {
    auto const fn = functions.find(entry.name);
    if (fn == functions.end()) return std::unexpected("Unknown entry: " + entry.name);
    auto const  first    = fn->second.begin;
    auto const  close    = tokens.close(first + 2);
    bool const  semantic = tokens[close + 1] == ":";
    auto const  brace    = close + (semantic ? 3 : 1);
    std::string output   = globals + resources;
    if (!vertex)
      output += R"(
cbuffer DncScene:register(b0){
 uint4 dnc_control:packoffset(c8);
 float4 dnc_options:packoffset(c10);
 float2 dnc_scale:packoffset(c11);
 float4 dnc_balance:packoffset(c13);
};
// t0..t7 belong to the effect, including its second sampler.
Texture2D dnc_backdrop:register(t8);
SamplerState dnc_point:register(s8);
float4 dnc_finish(float4 value,float2 position){
 float gain=abs(dnc_balance.x);
 if(gain>1){
   float3 eff=dnc_balance.x<0?value.rgb*saturate(value.a):value.rgb;
   float peak=max(eff.r,max(eff.g,eff.b));
   value.rgb*=lerp(1,gain,smoothstep(0.35,0.90,peak));
 }
 if(dnc_balance.w>0){
   uint w,h;
   dnc_backdrop.GetDimensions(w,h);
   float4 dst=dnc_backdrop.SampleLevel(dnc_point,position/float2(w,h),0);
   float3 src=saturate(value.rgb),base=saturate(dst.rgb),excess=max(dst.rgb-1,0);
   value.rgb=src*(1-base)+base*(1-src)+excess*(1-src);
   value.a=saturate(value.a*(1-saturate(dst.a))+saturate(dst.a)*(1-value.a));
 }
 value.rgb=max(value.rgb,0);
 return value;
}
bool dnc_passes(float alpha) {
 uint op=dnc_control.w>>1;
 float a=round(saturate(alpha)*255), ref=round(dnc_options.z*255);
 if(op==2)return a<ref;
 if(op==3)return a==ref;
 if(op==4)return a<=ref;
 if(op==5)return a>ref;
 if(op==6)return a!=ref;
 if(op==7)return a>=ref;
 return op==0 || op==8;
}
)";
    if (!constants.empty()) output += "cbuffer UserParams:register(b1){\n" + constants + "};\n";
    std::vector<std::string> words;
    words.reserve(tokens.data.size());
    for (auto const& token: tokens.data) words.emplace_back(token.text);
    for (auto const& [k, parameter]: instance_fields) {
      for (auto i = k; i < k + 5; ++i) words[i].clear();
      for (index i = 2; i < words.size(); ++i) {
        if (tokens[i] != tokens[k + 1] || tokens[i - 1] != ".") continue;
        words[i - 2].clear();
        words[i - 1].clear();
        words[i] = parameter;
      }
    }
    auto adjust = [&](index i, bool position) {
      auto const name = lower(tokens[i]);
      if (position && (name == "position" || name == "position0")) words[i] = "SV_Position";
      if (!position && (name == "color" || name == "color0")) words[i] = "SV_Target";
    };
    auto fields = [&](view type, auto action) {
      if (auto it = structures.find(type); it != structures.end()) {
        for (auto i = it->second.begin; i + 1 < it->second.end; ++i)
          if (tokens[i] == ":") action(i + 1);
      }
    };
    fields(tokens[first], [&](index i) { adjust(i, vertex); });
    if (semantic) {
      if (structures.contains(tokens[first])) {
        words[close + 1].clear();
        words[close + 2].clear();
      } else adjust(close + 2, vertex);
    }
    std::string wrapper, params, locals, args;
    std::string position = standalone ? "dnc_pos" : "";
    index       uniform  = 0;
    // The stock vertex shaders share this signature. Preserve its register order even for sparse PS inputs.
    if (!vertex && standalone)
      wrapper = std::string(tokens[first])
              + " dnc_pixel(float4 dnc_pos:SV_Position,float2 dnc_uv:TEXCOORD0,float4 dnc_color:COLOR0)"
              + (structures.contains(tokens[first]) ? "" : ":SV_Target")
              + "{\n";
    auto input = [](view name) -> std::string {
      auto const key = lower(name);
      if (key == "texcoord0" || key == "texcoord") return "dnc_uv";
      if (key == "color0" || key == "color") return "dnc_color";
      if (key == "vpos") return "floor(dnc_pos.xy*dnc_scale)";
      if (key == "position0" || key == "position" || key == "sv_position") return "dnc_pos";
      return {};
    };
    for (auto arg: arguments(first + 2)) {
      if (arg.begin == arg.end) return std::unexpected("Missing argument");
      if (tokens[arg.begin] == "uniform") {
        if (uniform >= entry.arguments.size()) return std::unexpected("Missing uniform value");
        locals += "const " + tokens.join(arg.begin + 1, arg.end) + "=(" + entry.arguments[uniform++] + ");\n";
        continue;
      }
      if (tokens[arg.begin] == "in") ++arg.begin;
      if (arg.begin + 2 > arg.end) return std::unexpected("Invalid entry parameter");
      auto const type = tokens[arg.begin];
      if (!vertex) {
        auto const name = std::string(tokens[arg.begin + 1]);
        fields(type, [&](index i) {
          adjust(i, true);
          if (!standalone && words[i] == "SV_Position") position = name + "." + std::string(tokens[i - 2]);
        });
        if (tokens[arg.begin + 2] == ":" && arg.begin + 3 < arg.end) {
          adjust(arg.begin + 3, true);
          if (!standalone && words[arg.begin + 3] == "SV_Position") position = name;
        }
      }
      if (!params.empty()) params += ',';
      for (auto i = arg.begin; i < arg.end; ++i) append(params, words[i], " ");
      if (vertex) continue;
      if (!args.empty()) args += ',';
      if (!standalone) {
        args += tokens[arg.begin + 1];
        continue;
      }
      if (structures.contains(type)) {
        auto const var = std::string(tokens[arg.begin + 1]);
        wrapper       += std::string(type) + " " + var + ";\n";
        bool bad_input = false;
        fields(type, [&](index j) {
          if (j < 2) {
            bad_input = true;
            return;
          }
          auto const mapped = input(tokens[j]);
          if (mapped.empty()) {
            bad_input = true;
            return;
          }
          wrapper.append(var).append(".").append(tokens[j - 2]).append("=").append(mapped).append(";\n");
        });
        if (bad_input) return std::unexpected("Unsupported pixel input");
        args += var;
      } else {
        if (arg.begin + 4 != arg.end || tokens[arg.begin + 2] != ":") return std::unexpected("Missing pixel semantic");
        auto const value = input(tokens[arg.begin + 3]);
        if (value.empty()) return std::unexpected("Unsupported pixel input");
        args += value;
      }
    }
    if (uniform != entry.arguments.size()) return std::unexpected("Too many uniform values");
    words[first + 2] = "(" + params;
    for (auto i = first + 3; i < close; ++i) words[i].clear();
    words[brace] += "\n" + locals;
    if (!vertex) {
      auto const type = std::string(tokens[first]);
      if (position.empty()) {
        if (!params.empty()) params += ',';
        params  += "float4 dnc_pos:SV_Position";
        position = "dnc_pos";
      }
      if (!standalone)
        wrapper = type + " dnc_pixel(" + params + ")" + (structures.contains(type) ? "" : ":SV_Target") + "{\n";
      auto color = type.ends_with('4') ? std::string{"dnc_result"} : std::string{};
      fields(type, [&](index i) {
        if (words[i] == "SV_Target" && tokens[i - 3].ends_with('4')) color = "dnc_result." + std::string(tokens[i - 2]);
      });
      auto alpha = color.empty() ? "1.0" : color + ".a";
      wrapper   += type + " dnc_result=" + entry.name + "(" + args + ");if(!dnc_passes(" + alpha + ")) discard;";
      if (!color.empty()) wrapper += color + "=dnc_finish(" + color + "," + position + ".xy);";
      wrapper += "return dnc_result;}\n";
    }
    for (auto const& s: samplers) {
      auto const n      = std::to_string(s.slot);
      auto const tex    = "dnc_texture" + n;
      auto const sample = "(dnc_sampler" + n + ",uv.xy";
      append(output, "float4 dnc_tex2Dlod", n, "(float4 uv){return ", tex, ".SampleLevel", sample, ",uv.w);}\n");
      append(output, "float4 dnc_tex2Dbias", n, "(float4 uv){return ", tex, ".SampleBias", sample, ",uv.w);}\n");
      append(output, "float4 dnc_tex2Dproj", n, "(float4 uv){return ", tex, ".Sample", sample, "/uv.w);}\n");
    }
    for (auto range: body) {
      if (vertex && range.begin < first && first < range.end)
        for (auto k = range.begin; k < first; ++k) words[k].clear();
      for (auto i = range.begin; i < range.end; ++i) {
        auto const op = tokens[i];
        // Legacy effect accumulators (SoftBlur2 etc.) read the local before the first assignment.
        if (
          tokens[range.begin] != "struct"
          && i + 2 < range.end
          && tokens[i + 2] == ";"
          && !tokens[i + 1].empty()
          && identifier(tokens[i + 1].front())
        ) {
          auto const base = op.size() > 1 && op.back() >= '1' && op.back() <= '4' ? op.substr(0, op.size() - 1) : op;
          if (base == "float" || base == "half" || base == "int" || base == "uint" || base == "bool")
            words[i + 1] += "=0";
        }
        bool const is_tex2d = op == "tex2D";
        bool const is_tex_call =
          is_tex2d || op == "tex2Dgrad" || op == "tex2Dlod" || op == "tex2Dbias" || op == "tex2Dproj";
        if (is_tex_call && tokens[i + 1] == "(" && tokens[i + 3] == ",") {
          auto const it = std::ranges::find(samplers, tokens[i + 2], &Resource::name);
          if (it == samplers.end()) return std::unexpected("Undeclared sampler");
          auto const n = std::to_string(it->slot);
          if (is_tex2d || op == "tex2Dgrad") {
            auto const grad = op == "tex2Dgrad" || arguments(i + 1).size() == 4;
            words[i]        = "dnc_texture" + n + (grad ? ".SampleGrad" : ".Sample");
            words[i + 2]    = "dnc_sampler" + n;
          } else {
            words[i] = "dnc_" + std::string(op) + n;
            words[i + 2].clear();
            words[i + 3].clear();
          }
        }
        append(output, words[i], " ");
      }
      if (tokens[range.begin] == "struct") output += ';';
      output += '\n';
    }
    return output + wrapper;
  }

  auto reflect(bytecode const& code, Pass& pass) -> status {
    Com<ID3D12ShaderReflection> reflection;
    void*                       result_ptr{};
    if (FAILED(D3DReflect(code.data(), code.size(), IID_ID3D12ShaderReflection, &result_ptr)) || !result_ptr)
      return std::unexpected("D3DReflect failed");
    reflection.ptr = static_cast<ID3D12ShaderReflection*>(result_ptr);
    D3D12_SHADER_DESC desc{};
    if (FAILED(ID3D12ShaderReflection_GetDesc(reflection.ptr, &desc)))
      return std::unexpected("Missing shader descriptor");
    for (UINT i = 0; i < desc.BoundResources; ++i) {
      D3D12_SHADER_INPUT_BIND_DESC resource{
        nullptr, D3D_SIT_CBUFFER, 0, 0, 0, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0
      };
      if (FAILED(ID3D12ShaderReflection_GetResourceBindingDesc(reflection.ptr, i, &resource)))
        return std::unexpected("Invalid binding");
      if (resource.Type == D3D_SIT_TEXTURE) {
        if (resource.BindPoint == 8 && view(resource.Name) == "dnc_backdrop") continue;
        auto const it = std::ranges::find(samplers, static_cast<int>(resource.BindPoint), &Resource::slot);
        if (it == samplers.end()) return std::unexpected("Unmapped texture");
        if (std::ranges::find(pass.textures, resource.BindPoint, &Texture::slot) == pass.textures.end())
          pass.textures.push_back({it->texture, resource.BindPoint});
      }
      if (resource.Type != D3D_SIT_CBUFFER) continue;
      if (resource.BindPoint == 0 && view(resource.Name) == "DncScene") continue;
      if (resource.BindPoint != 1 || view(resource.Name) != "UserParams")
        return std::unexpected("Unexpected constant buffer");
      auto*                    buffer = ID3D12ShaderReflection_GetConstantBufferByName(reflection.ptr, resource.Name);
      D3D12_SHADER_BUFFER_DESC info{};
      if (!buffer || FAILED(ID3D12ShaderReflectionConstantBuffer_GetDesc(buffer, &info)))
        return std::unexpected("Missing constant layout");
      if (pass.cbuffer_size && pass.cbuffer_size != info.Size) return std::unexpected("Inconsistent constant layout");
      if (pass.cbuffer_size) continue;
      pass.cbuffer_size = info.Size;
      pass.defaults.resize(info.Size);
      for (UINT j = 0; j < info.Variables; ++j) {
        auto*                      variable = ID3D12ShaderReflectionConstantBuffer_GetVariableByIndex(buffer, j);
        D3D12_SHADER_VARIABLE_DESC var{};
        if (!variable || FAILED(ID3D12ShaderReflectionVariable_GetDesc(variable, &var)))
          return std::unexpected("Invalid constant");
        auto*                  type = ID3D12ShaderReflectionVariable_GetType(variable);
        D3D12_SHADER_TYPE_DESC shape{};
        if (
          !type
          || FAILED(ID3D12ShaderReflectionType_GetDesc(type, &shape))
          || var.StartOffset > info.Size
          || var.Size > info.Size - var.StartOffset
        )
          return std::unexpected("Invalid parameter layout");
        if (var.DefaultValue)
          std::ranges::copy_n(
            static_cast<std::byte const*>(var.DefaultValue), var.Size, pass.defaults.data() + var.StartOffset
          );
        auto const semantic{semantics.find(var.Name)};
        pass.constants.push_back(
          {var.Name,
           var.StartOffset,
           var.Size,
           shape.Rows,
           shape.Columns,
           shape.Elements,
           shape.Class == D3D_SVC_MATRIX_ROWS,
           shape.Type == D3D_SVT_INT    ? scalar_type::int_type
           : shape.Type == D3D_SVT_UINT ? scalar_type::uint_type
           : shape.Type == D3D_SVT_BOOL ? scalar_type::bool_type
                                        : scalar_type::float_type,
           semantic == semantics.end() ? std::string{} : semantic->second}
        );
      }
    }
    return {};
  }

  auto compile_stage(Pass& pass, Entry const& entry, bool vertex, bool standalone) -> status {
    if (entry.name.empty()) return {};
    auto text = translate(entry, vertex, standalone);
    if (!text) return std::unexpected(text.error());
    if (diagnostics) diagnostics->translated += *text;
    Com<ID3DBlob> code, errors;
    auto const*   name = !vertex ? "dnc_pixel" : entry.name.c_str();
    if (
      FAILED(D3DCompile(
        text->data(),
        text->size(),
        nullptr,
        nullptr,
        nullptr,
        name,
        vertex ? "vs_5_0" : "ps_5_0",
        D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        &code.ptr,
        &errors.ptr
      ))
    ) {
      return std::unexpected(
        errors.ptr ? std::string(static_cast<char const*>(ID3D10Blob_GetBufferPointer(errors.ptr)))
                   : "D3DCompile failed"
      );
    }
    if (diagnostics && errors.ptr)
      diagnostics->warnings += static_cast<char const*>(ID3D10Blob_GetBufferPointer(errors.ptr));
    auto&       bytes = vertex ? pass.vertex : pass.pixel;
    auto const* start = static_cast<std::byte const*>(ID3D10Blob_GetBufferPointer(code.ptr));
    bytes.assign(start, start + ID3D10Blob_GetBufferSize(code.ptr));
    return reflect(bytes, pass);
  }

  auto run(view source) -> result<Program> {
    if (auto ok = tokens.lex(source); !ok) return std::unexpected(ok.error());
    if (auto ok = parse(); !ok) return std::unexpected(ok.error());
    for (auto const& group: groups) {
      auto& tech = program.techniques.emplace_back();
      tech.name  = group.name;
      for (auto const& stage: group.passes) {
        auto& pass = tech.passes.emplace_back();
        pass.name  = stage.name;
        if (auto ok = compile_stage(pass, stage.vs, true, false); !ok) return std::unexpected(ok.error());
        if (auto ok = compile_stage(pass, stage.ps, false, stage.vs.name.empty()); !ok)
          return std::unexpected(ok.error());
      }
    }
    return std::move(program);
  }
};
}  // namespace

auto compile(std::string_view source, Diagnostics* diagnostics) -> std::expected<Program, std::string> {
  Compiler compiler;
  compiler.diagnostics = diagnostics;
  if (diagnostics) *diagnostics = {};
  return compiler.run(source);
}
}  // namespace engine::shader
