module dnc.engine.script.client;
import std;
import dnc.engine.script.bind;
import dnc.engine.core.record;
import dnc.engine.core.directory;
import dnc.engine.script.native;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;
import dnc.engine.core.utility;

namespace engine::runtime {
using script::evaluate_numeric;
using script::to_mbcs;
using script::to_wide;
using utility::PathProperty;

void ScriptEngineCache::clear_contents() { clear(); }

namespace {
constexpr auto sx = std::to_underlying(script::Dialect::ph3sx);
constexpr auto zl = std::to_underlying(script::Dialect::zlabel);

struct StandardLibrary {
  [[= script::ScriptFn{"Float_Classify", false, {}, sx, 1}]]
  static value call_Float_Classify_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Float_Classify", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Float_IsNan", false, {}, sx, 1}]]
  static value call_Float_IsNan_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Float_IsNan", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Float_IsInf", false, {}, sx, 1}]]
  static value call_Float_IsInf_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Float_IsInf", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Float_GetSign", false, {}, sx, 1}]]
  static value call_Float_GetSign_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Float_GetSign", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Float_CopySign", false, {}, sx, 2}]]
  static value call_Float_CopySign_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Float_CopySign", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"min", false, {}, sx, 2}]]
  static value call_min_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("min", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"max", false, {}, sx, 2}]]
  static value call_max_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("max", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"clamp", false, {}, sx, 3}]]
  static value call_clamp_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("clamp", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"log2", false, {}, sx, 1}]]
  static value call_log2_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("log2", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"logn", false, {}, sx, 2}]]
  static value call_logn_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("logn", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"erf", false, {}, sx, 1}]]
  static value call_erf_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("erf", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"gamma", false, {}, sx, 1}]]
  static value call_gamma_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("gamma", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"sincos", false, {}, sx, 1}]]
  static value call_sincos_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("sincos", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"cossin", false, {}, zl, 1}]]
  static value call_cossin_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("cossin", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rcos", false, {}, sx, 1}]]
  static value call_rcos_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rcos", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rsin", false, {}, sx, 1}]]
  static value call_rsin_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rsin", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rtan", false, {}, sx, 1}]]
  static value call_rtan_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rtan", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rsincos", false, {}, sx, 1}]]
  static value call_rsincos_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rsincos", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rcossin", false, {}, zl, 1}]]
  static value call_rcossin_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rcossin", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"sec", false, {}, zl, 1}]]
  static value call_sec_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("sec", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"csc", false, {}, zl, 1}]]
  static value call_csc_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("csc", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"cot", false, {}, zl, 1}]]
  static value call_cot_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("cot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rsec", false, {}, zl, 1}]]
  static value call_rsec_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rsec", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rcsc", false, {}, zl, 1}]]
  static value call_rcsc_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rcsc", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rcot", false, {}, zl, 1}]]
  static value call_rcot_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rcot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"racos", false, {}, sx, 1}]]
  static value call_racos_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("racos", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rasin", false, {}, sx, 1}]]
  static value call_rasin_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rasin", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ratan", false, {}, sx, 1}]]
  static value call_ratan_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ratan", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ratan2", false, {}, sx, 2}]]
  static value call_ratan2_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ratan2", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"asec", false, {}, zl, 1}]]
  static value call_asec_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("asec", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"acsc", false, {}, zl, 1}]]
  static value call_acsc_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("acsc", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"acot", false, {}, zl, 1}]]
  static value call_acot_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("acot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rasec", false, {}, zl, 1}]]
  static value call_rasec_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rasec", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"racsc", false, {}, zl, 1}]]
  static value call_racsc_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("racsc", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"racot", false, {}, zl, 1}]]
  static value call_racot_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("racot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"cas", false, {}, zl, 1}]]
  static value call_cas_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("cas", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rcas", false, {}, zl, 1}]]
  static value call_rcas_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rcas", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"cosh", false, {}, zl, 1}]]
  static value call_cosh_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("cosh", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"sinh", false, {}, zl, 1}]]
  static value call_sinh_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("sinh", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"tanh", false, {}, zl, 1}]]
  static value call_tanh_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("tanh", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"acosh", false, {}, zl, 1}]]
  static value call_acosh_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("acosh", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"asinh", false, {}, zl, 1}]]
  static value call_asinh_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("asinh", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"atanh", false, {}, zl, 1}]]
  static value call_atanh_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("atanh", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"sech", false, {}, zl, 1}]]
  static value call_sech_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("sech", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"csch", false, {}, zl, 1}]]
  static value call_csch_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("csch", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"coth", false, {}, zl, 1}]]
  static value call_coth_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("coth", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"asech", false, {}, zl, 1}]]
  static value call_asech_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("asech", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"acsch", false, {}, zl, 1}]]
  static value call_acsch_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("acsch", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"acoth", false, {}, zl, 1}]]
  static value call_acoth_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("acoth", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"triangular", false, {}, zl, 1}]]
  static value call_triangular_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("triangular", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"tetrahedral", false, {}, zl, 1}]]
  static value call_tetrahedral_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("tetrahedral", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"nsimplex", false, {}, zl, 2}]]
  static value call_nsimplex_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("nsimplex", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ToDegrees", false, {}, sx, 1}]]
  static value call_ToDegrees_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ToDegrees", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ToRadians", false, {}, sx, 1}]]
  static value call_ToRadians_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ToRadians", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"NormalizeAngle", false, {}, sx, 1}]]
  static value call_NormalizeAngle_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("NormalizeAngle", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"NormalizeAngleR", false, {}, sx, 1}]]
  static value call_NormalizeAngleR_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("NormalizeAngleR", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"AngularDistance", false, {}, sx, 2}]]
  static value call_AngularDistance_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("AngularDistance", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"AngularDistanceR", false, {}, sx, 2}]]
  static value call_AngularDistanceR_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("AngularDistanceR", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ReflectAngle", false, {}, sx, 2}]]
  static value call_ReflectAngle_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ReflectAngle", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ReflectAngleR", false, {}, sx, 2}]]
  static value call_ReflectAngleR_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ReflectAngleR", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"exp", false, {}, sx, 1}]]
  static value call_exp_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("exp", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"sqrt", false, {}, sx, 1}]]
  static value call_sqrt_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("sqrt", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"cbrt", false, {}, sx, 1}]]
  static value call_cbrt_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("cbrt", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"nroot", false, {}, sx, 2}]]
  static value call_nroot_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("nroot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"hypot", false, {}, sx, 2}]]
  static value call_hypot_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("hypot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"distance", false, {}, sx, 4}]]
  static value call_distance_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("distance", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"distancesq", false, {}, sx, 4}]]
  static value call_distancesq_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("distancesq", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"dottheta", false, {}, sx, 4}]]
  static value call_dottheta_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("dottheta", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rdottheta", false, {}, sx, 4}]]
  static value call_rdottheta_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rdottheta", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"PolarToCartesian", false, {}, zl, 2}]]
  static value call_PolarToCartesian_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("PolarToCartesian", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"PolarToCartesianR", false, {}, zl, 2}]]
  static value call_PolarToCartesianR_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("PolarToCartesianR", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"CartesianToPolar", false, {}, zl, 2}]]
  static value call_CartesianToPolar_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("CartesianToPolar", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"CartesianToPolarR", false, {}, zl, 2}]]
  static value call_CartesianToPolarR_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("CartesianToPolarR", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rand_int", false, {}, sx, 2}]]
  static value call_rand_int_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rand_int", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"prand", false, {}, sx, 2}]]
  static value call_prand_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("prand", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"prand_int", false, {}, sx, 2}]]
  static value call_prand_int_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("prand_int", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rand_array", false, {}, zl, 3}]]
  static value call_rand_array_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rand_array", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"rand_int_array", false, {}, zl, 3}]]
  static value call_rand_int_array_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("rand_int_array", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"prand_array", false, {}, zl, 3}]]
  static value call_prand_array_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("prand_array", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"prand_int_array", false, {}, zl, 3}]]
  static value call_prand_int_array_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("prand_int_array", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"choose", false, {}, zl, 1}]]
  static value call_choose_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("choose", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"pchoose", false, {}, zl, 1}]]
  static value call_pchoose_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("pchoose", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"shuffle", false, {}, zl, 1}]]
  static value call_shuffle_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("shuffle", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"pshuffle", false, {}, zl, 1}]]
  static value call_pshuffle_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("pshuffle", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"psrand", false, {}, sx, 1}]]
  static value call_psrand_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("psrand", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"count_rand", false, {}, sx, 0}]]
  static value call_count_rand_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("count_rand", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"count_prand", false, {}, sx, 0}]]
  static value call_count_prand_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("count_prand", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"reset_count_rand", false, {}, sx, 0}]]
  static value call_reset_count_rand_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("reset_count_rand", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"reset_count_prand", false, {}, sx, 0}]]
  static value call_reset_count_prand_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("reset_count_prand", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Linear", false, {}, sx, 3}]]
  static value call_Interpolate_Linear_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Linear", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Smooth", false, {}, sx, 3}]]
  static value call_Interpolate_Smooth_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Smooth", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Smoother", false, {}, sx, 3}]]
  static value call_Interpolate_Smoother_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Smoother", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Accelerate", false, {}, sx, 3}]]
  static value call_Interpolate_Accelerate_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Accelerate", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Decelerate", false, {}, sx, 3}]]
  static value call_Interpolate_Decelerate_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Decelerate", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Modulate", false, {}, sx, 4}]]
  static value call_Interpolate_Modulate_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Modulate", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Overshoot", false, {}, sx, 4}]]
  static value call_Interpolate_Overshoot_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Overshoot", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_QuadraticBezier", false, {}, sx, 4}]]
  static value call_Interpolate_QuadraticBezier_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_QuadraticBezier", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_CubicBezier", false, {}, sx, 5}]]
  static value call_Interpolate_CubicBezier_5(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_CubicBezier", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_Hermite", false, {}, sx, 9}]]
  static value call_Interpolate_Hermite_9(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_Hermite", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_X", false, {}, sx, 4}]]
  static value call_Interpolate_X_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_X", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_X_PackedInt", false, {}, sx, 4}]]
  static value call_Interpolate_X_PackedInt_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_X_PackedInt", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_X_Angle", false, {}, sx, 4}]]
  static value call_Interpolate_X_Angle_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_X_Angle", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_X_AngleR", false, {}, sx, 4}]]
  static value call_Interpolate_X_AngleR_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_X_AngleR", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Interpolate_X_Array", false, {}, sx, 3}]]
  static value call_Interpolate_X_Array_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Interpolate_X_Array", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_U_VAD", false, {}, zl, 3}]]
  static value call_Kinematic_U_VAD_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_U_VAD", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_U_VAT", false, {}, zl, 3}]]
  static value call_Kinematic_U_VAT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_U_VAT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_U_VDT", false, {}, zl, 3}]]
  static value call_Kinematic_U_VDT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_U_VDT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_U_ADT", false, {}, zl, 3}]]
  static value call_Kinematic_U_ADT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_U_ADT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_V_UAD", false, {}, zl, 3}]]
  static value call_Kinematic_V_UAD_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_V_UAD", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_V_UAT", false, {}, zl, 3}]]
  static value call_Kinematic_V_UAT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_V_UAT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_V_UDT", false, {}, zl, 3}]]
  static value call_Kinematic_V_UDT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_V_UDT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_V_ADT", false, {}, zl, 3}]]
  static value call_Kinematic_V_ADT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_V_ADT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_A_UVD", false, {}, zl, 3}]]
  static value call_Kinematic_A_UVD_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_A_UVD", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_A_UVT", false, {}, zl, 3}]]
  static value call_Kinematic_A_UVT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_A_UVT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_A_UDT", false, {}, zl, 3}]]
  static value call_Kinematic_A_UDT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_A_UDT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_A_VDT", false, {}, zl, 3}]]
  static value call_Kinematic_A_VDT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_A_VDT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_D_UVA", false, {}, zl, 3}]]
  static value call_Kinematic_D_UVA_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_D_UVA", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_D_UVT", false, {}, zl, 3}]]
  static value call_Kinematic_D_UVT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_D_UVT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_D_UAT", false, {}, zl, 3}]]
  static value call_Kinematic_D_UAT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_D_UAT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_D_VAT", false, {}, zl, 3}]]
  static value call_Kinematic_D_VAT_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_D_VAT", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_T_UVA", false, {}, zl, 3}]]
  static value call_Kinematic_T_UVA_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_T_UVA", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_T_UVD", false, {}, zl, 3}]]
  static value call_Kinematic_T_UVD_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_T_UVD", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_T_UAD", false, {}, zl, 3}]]
  static value call_Kinematic_T_UAD_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_T_UAD", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Kinematic_T_VAD", false, {}, zl, 3}]]
  static value call_Kinematic_T_VAD_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Kinematic_T_VAD", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Rotate2D", false, {}, sx, 3}]]
  static value call_Rotate2D_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Rotate2D", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Rotate2D", false, {}, sx, 5}]]
  static value call_Rotate2D_5(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Rotate2D", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Rotate3D", false, {}, sx, 6}]]
  static value call_Rotate3D_6(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Rotate3D", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"Rotate3D", false, {}, sx, 9}]]
  static value call_Rotate3D_9(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("Rotate3D", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IntToString", false, {}, sx, 1}]]
  static value call_IntToString_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IntToString", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"itoa", false, {}, sx, 1}]]
  static value call_itoa_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("itoa", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"StringFormat", false, {}, sx, -4}]]
  static value call_StringFormat_4(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("StringFormat", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"atoi", false, {}, sx, 1}]]
  static value call_atoi_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("atoi", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"atoi", false, {}, sx, 2}]]
  static value call_atoi_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("atoi", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ToUpper", false, {}, zl, 1}]]
  static value call_ToUpper_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ToUpper", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"ToLower", false, {}, zl, 1}]]
  static value call_ToLower_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("ToLower", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsUpper", false, {}, zl, 1}]]
  static value call_IsUpper_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsUpper", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsLower", false, {}, zl, 1}]]
  static value call_IsLower_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsLower", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsAlpha", false, {}, zl, 1}]]
  static value call_IsAlpha_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsAlpha", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsAlnum", false, {}, zl, 1}]]
  static value call_IsAlnum_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsAlnum", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsAscii", false, {}, zl, 1}]]
  static value call_IsAscii_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsAscii", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"SplitString2", false, {}, sx, 2}]]
  static value call_SplitString2_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("SplitString2", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"RegexMatch", false, {}, sx, 2}]]
  static value call_RegexMatch_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("RegexMatch", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"RegexMatchRepeated", false, {}, sx, 2}]]
  static value call_RegexMatchRepeated_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("RegexMatchRepeated", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"RegexReplace", false, {}, sx, 3}]]
  static value call_RegexReplace_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("RegexReplace", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"DigitToArray", false, {}, zl, 1}]]
  static value call_DigitToArray_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("DigitToArray", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"DigitToArray", false, {}, zl, 2}]]
  static value call_DigitToArray_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("DigitToArray", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"CountDigits", false, {}, zl, 1}]]
  static value call_CountDigits_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("CountDigits", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetPoints_Line", false, {}, zl, 5}]]
  static value call_GetPoints_Line_5(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetPoints_Line", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetPoints_Circle", false, {}, zl, 5}]]
  static value call_GetPoints_Circle_5(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetPoints_Circle", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetPoints_Ellipse", false, {}, zl, 7}]]
  static value call_GetPoints_Ellipse_7(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetPoints_Ellipse", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetPoints_EquidistantEllipse", false, {}, zl, 7}]]
  static value call_GetPoints_EquidistantEllipse_7(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetPoints_EquidistantEllipse", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetPoints_RegularPolygon", false, {}, zl, 7}]]
  static value call_GetPoints_RegularPolygon_7(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetPoints_RegularPolygon", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetParentScriptDirectory", false, {}, sx, 0}]]
  static value call_GetParentScriptDirectory_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetParentScriptDirectory", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetCurrentScriptPath", false, {}, zl, 0}]]
  static value call_GetCurrentScriptPath_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetCurrentScriptPath", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetWorkingDirectory", false, {}, sx, 0}]]
  static value call_GetWorkingDirectory_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetWorkingDirectory", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetModuleName", false, {}, sx, 0}]]
  static value call_GetModuleName_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetModuleName", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetFileDirectoryFromModule", false, {}, sx, 1}]]
  static value call_GetFileDirectoryFromModule_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetFileDirectoryFromModule", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetFileTopDirectory", false, {}, sx, 1}]]
  static value call_GetFileTopDirectory_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetFileTopDirectory", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetFileName", false, {}, sx, 1}]]
  static value call_GetFileName_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetFileName", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetFileNameWithoutExtension", false, {}, sx, 1}]]
  static value call_GetFileNameWithoutExtension_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetFileNameWithoutExtension", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetFileExtension", false, {}, sx, 1}]]
  static value call_GetFileExtension_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetFileExtension", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsFileExists", false, {}, sx, 1}]]
  static value call_IsFileExists_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsFileExists", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsDirectoryExists", false, {}, sx, 1}]]
  static value call_IsDirectoryExists_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsDirectoryExists", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetSystemTimeMilliS", false, {}, sx, 0}]]
  static value call_GetSystemTimeMilliS_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetSystemTimeMilliS", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetSystemTimeMicroS", false, {}, zl, 0}]]
  static value call_GetSystemTimeMicroS_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetSystemTimeMicroS", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetSystemTimeNanoS", false, {}, sx, 0}]]
  static value call_GetSystemTimeNanoS_0(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetSystemTimeNanoS", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"WriteLog", false, {}, sx, -2}]]
  static value call_WriteLog_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("WriteLog", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"RaiseMessageWindow", false, {}, sx, 2}]]
  static value call_RaiseMessageWindow_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("RaiseMessageWindow", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"RaiseMessageWindow", false, {}, sx, 3}]]
  static value call_RaiseMessageWindow_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("RaiseMessageWindow", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetCommonData", false, {}, sx, 1}]]
  static value call_GetCommonData_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetCommonData", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetAreaCommonData", false, {}, sx, 2}]]
  static value call_GetAreaCommonData_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetAreaCommonData", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"DeleteWholeAreaCommonData", false, {}, sx, 1}]]
  static value call_DeleteWholeAreaCommonData_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("DeleteWholeAreaCommonData", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"LoadCommonDataValuePointer", false, {}, sx, 1}]]
  static value call_LoadCommonDataValuePointer_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("LoadCommonDataValuePointer", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"LoadCommonDataValuePointer", false, {}, sx, 2}]]
  static value call_LoadCommonDataValuePointer_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("LoadCommonDataValuePointer", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"LoadAreaCommonDataValuePointer", false, {}, sx, 2}]]
  static value call_LoadAreaCommonDataValuePointer_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("LoadAreaCommonDataValuePointer", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"LoadAreaCommonDataValuePointer", false, {}, sx, 3}]]
  static value call_LoadAreaCommonDataValuePointer_3(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("LoadAreaCommonDataValuePointer", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"IsValidCommonDataValuePointer", false, {}, sx, 1}]]
  static value call_IsValidCommonDataValuePointer_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("IsValidCommonDataValuePointer", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"SetCommonDataPtr", false, {}, sx, 2}]]
  static value call_SetCommonDataPtr_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("SetCommonDataPtr", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetCommonDataPtr", false, {}, sx, 1}]]
  static value call_GetCommonDataPtr_1(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetCommonDataPtr", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"GetCommonDataPtr", false, {}, sx, 2}]]
  static value call_GetCommonDataPtr_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("GetCommonDataPtr", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"SaveCommonDataAreaA2", false, {}, sx, 2}]]
  static value call_SaveCommonDataAreaA2_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("SaveCommonDataAreaA2", *vm, {a, static_cast<std::size_t>(n)});
  }
  [[= script::ScriptFn{"LoadCommonDataAreaA2", false, {}, sx, 2}]]
  static value call_LoadCommonDataAreaA2_2(script_machine* vm, int n, value const* a) {
    return static_cast<ScriptClientBase*>(vm->data)->standard("LoadCommonDataAreaA2", *vm, {a, static_cast<std::size_t>(n)});
  }
};

enum class CoreConstant { null_value [[= script::ScriptConst{"NULL"}]] };
enum class StandardConstant {
  inf [[= script::ScriptConst{"INF", sx}]],
  nan [[= script::ScriptConst{"NAN", sx}]],
  float_type_subnormal [[= script::ScriptConst{"FLOAT_TYPE_SUBNORMAL", sx}]],
  float_type_normal [[= script::ScriptConst{"FLOAT_TYPE_NORMAL", sx}]],
  float_type_zero [[= script::ScriptConst{"FLOAT_TYPE_ZERO", sx}]],
  float_type_infinity [[= script::ScriptConst{"FLOAT_TYPE_INFINITY", sx}]],
  float_type_nan [[= script::ScriptConst{"FLOAT_TYPE_NAN", sx}]],
  var_int [[= script::ScriptConst{"VAR_INT", sx}]],
  var_float [[= script::ScriptConst{"VAR_FLOAT", sx}]],
  var_char [[= script::ScriptConst{"VAR_CHAR", sx}]],
  var_bool [[= script::ScriptConst{"VAR_BOOL", sx}]],
  var_array [[= script::ScriptConst{"VAR_ARRAY", sx}]],
  var_string [[= script::ScriptConst{"VAR_STRING", sx}]],
  lerp_linear [[= script::ScriptConst{"LERP_LINEAR", sx}]],
  lerp_smooth [[= script::ScriptConst{"LERP_SMOOTH", sx}]],
  lerp_smoother [[= script::ScriptConst{"LERP_SMOOTHER", sx}]],
  lerp_accelerate [[= script::ScriptConst{"LERP_ACCELERATE", sx}]],
  lerp_decelerate [[= script::ScriptConst{"LERP_DECELERATE", sx}]],
  math_pi [[= script::ScriptConst{"M_PI", sx}]],
  math_pi_2 [[= script::ScriptConst{"M_PI_2", sx}]],
  math_pi_4 [[= script::ScriptConst{"M_PI_4", sx}]],
  math_pi_x2 [[= script::ScriptConst{"M_PI_X2", sx}]],
  math_pi_x4 [[= script::ScriptConst{"M_PI_X4", sx}]],
  math_1_pi [[= script::ScriptConst{"M_1_PI", sx}]],
  math_2_pi [[= script::ScriptConst{"M_2_PI", sx}]],
  math_sqrtpi [[= script::ScriptConst{"M_SQRTPI", sx}]],
  math_1_sqrtpi [[= script::ScriptConst{"M_1_SQRTPI", sx}]],
  math_2_sqrtpi [[= script::ScriptConst{"M_2_SQRTPI", sx}]],
  math_sqrt2 [[= script::ScriptConst{"M_SQRT2", sx}]],
  math_sqrt2_2 [[= script::ScriptConst{"M_SQRT2_2", sx}]],
  math_sqrt2_x2 [[= script::ScriptConst{"M_SQRT2_X2", sx}]],
  math_e [[= script::ScriptConst{"M_E", sx}]],
  math_log2e [[= script::ScriptConst{"M_LOG2E", sx}]],
  math_log10e [[= script::ScriptConst{"M_LOG10E", sx}]],
  math_ln2 [[= script::ScriptConst{"M_LN2", sx}]],
  math_ln10 [[= script::ScriptConst{"M_LN10", sx}]],
  math_phi [[= script::ScriptConst{"M_PHI", sx}]],
  math_1_phi [[= script::ScriptConst{"M_1_PHI", sx}]],
  status_invalid [[= script::ScriptConst{"STATUS_INVALID", sx}]],
  status_loading [[= script::ScriptConst{"STATUS_LOADING", sx}]],
  status_loaded [[= script::ScriptConst{"STATUS_LOADED", sx}]],
  status_running [[= script::ScriptConst{"STATUS_RUNNING", sx}]],
  status_paused [[= script::ScriptConst{"STATUS_PAUSED", sx}]],
  status_closing [[= script::ScriptConst{"STATUS_CLOSING", sx}]],
};

template<int I>
value constant_value(script_machine* vm, int, value const*) {
  using namespace std::numbers;
  [[maybe_unused]] constexpr double sqrtp = 1.772453850905516;
  constexpr auto key = static_cast<StandardConstant>(I);
  if constexpr (key == StandardConstant::inf) return {vm->get_engine()->get_real_type(), std::numeric_limits<double>::infinity()};
  if constexpr (key == StandardConstant::nan) return {vm->get_engine()->get_real_type(), std::numeric_limits<double>::quiet_NaN()};
  if constexpr (key == StandardConstant::float_type_subnormal) return value::integer(std::fpclassify(std::numeric_limits<double>::denorm_min()));
  if constexpr (key == StandardConstant::float_type_normal) return value::integer(std::fpclassify(1.));
  if constexpr (key == StandardConstant::float_type_zero) return value::integer(std::fpclassify(0.));
  if constexpr (key == StandardConstant::float_type_infinity) return value::integer(std::fpclassify(std::numeric_limits<double>::infinity()));
  if constexpr (key == StandardConstant::float_type_nan) return value::integer(std::fpclassify(std::numeric_limits<double>::quiet_NaN()));
  if constexpr (key == StandardConstant::var_int) return value::integer(1);
  if constexpr (key == StandardConstant::var_float) return value::integer(2);
  if constexpr (key == StandardConstant::var_char) return value::integer(4);
  if constexpr (key == StandardConstant::var_bool) return value::integer(8);
  if constexpr (key == StandardConstant::var_array) return value::integer(16);
  if constexpr (key == StandardConstant::var_string) return value::integer(64);
  if constexpr (key == StandardConstant::lerp_linear) return value::integer(0);
  if constexpr (key == StandardConstant::lerp_smooth) return value::integer(1);
  if constexpr (key == StandardConstant::lerp_smoother) return value::integer(2);
  if constexpr (key == StandardConstant::lerp_accelerate) return value::integer(3);
  if constexpr (key == StandardConstant::lerp_decelerate) return value::integer(4);
  if constexpr (key == StandardConstant::math_pi) return {vm->get_engine()->get_real_type(), pi};
  if constexpr (key == StandardConstant::math_pi_2) return {vm->get_engine()->get_real_type(), pi / 2};
  if constexpr (key == StandardConstant::math_pi_4) return {vm->get_engine()->get_real_type(), pi / 4};
  if constexpr (key == StandardConstant::math_pi_x2) return {vm->get_engine()->get_real_type(), 2 * pi};
  if constexpr (key == StandardConstant::math_pi_x4) return {vm->get_engine()->get_real_type(), 4 * pi};
  if constexpr (key == StandardConstant::math_1_pi) return {vm->get_engine()->get_real_type(), 1 / pi};
  if constexpr (key == StandardConstant::math_2_pi) return {vm->get_engine()->get_real_type(), 2 / pi};
  if constexpr (key == StandardConstant::math_sqrtpi) return {vm->get_engine()->get_real_type(), sqrtp};
  if constexpr (key == StandardConstant::math_1_sqrtpi) return {vm->get_engine()->get_real_type(), 1 / sqrtp};
  if constexpr (key == StandardConstant::math_2_sqrtpi) return {vm->get_engine()->get_real_type(), 2 / sqrtp};
  if constexpr (key == StandardConstant::math_sqrt2) return {vm->get_engine()->get_real_type(), sqrt2};
  if constexpr (key == StandardConstant::math_sqrt2_2) return {vm->get_engine()->get_real_type(), sqrt2 / 2};
  if constexpr (key == StandardConstant::math_sqrt2_x2) return {vm->get_engine()->get_real_type(), 2 * sqrt2};
  if constexpr (key == StandardConstant::math_e) return {vm->get_engine()->get_real_type(), e};
  if constexpr (key == StandardConstant::math_log2e) return {vm->get_engine()->get_real_type(), log2e};
  if constexpr (key == StandardConstant::math_log10e) return {vm->get_engine()->get_real_type(), log10e};
  if constexpr (key == StandardConstant::math_ln2) return {vm->get_engine()->get_real_type(), ln2};
  if constexpr (key == StandardConstant::math_ln10) return {vm->get_engine()->get_real_type(), ln10};
  if constexpr (key == StandardConstant::math_phi) return {vm->get_engine()->get_real_type(), phi};
  if constexpr (key == StandardConstant::math_1_phi) return {vm->get_engine()->get_real_type(), 1 / phi};
  if constexpr (key == StandardConstant::status_invalid) return value::integer(0);
  if constexpr (key == StandardConstant::status_loading) return value::integer(1);
  if constexpr (key == StandardConstant::status_loaded) return value::integer(2);
  if constexpr (key == StandardConstant::status_running) return value::integer(3);
  if constexpr (key == StandardConstant::status_paused) return value::integer(4);
  if constexpr (key == StandardConstant::status_closing) return value::integer(5);
}

constexpr auto common_function = script::collect_bindings<ScriptClientBase, script::DxAdapter>(
  std::to_underlying(script::Dialect::core), "GetScriptArgument");
constexpr auto common_constants = script::collect_constants<CoreConstant, function,
  [](std::string_view name, auto) { return script::dx_constant<0>(name); }>();
constexpr auto standard_function = script::collect_bindings<StandardLibrary, script::DxAdapter>(sx | zl);
constexpr auto standard_constants = script::collect_constants<StandardConstant, function,
  [](std::string_view name, auto id) { return function{name, constant_value<decltype(id)::value>, 0}; }>();
static_assert(common_function.size() == 48);

struct Timing {
  ClientServices const& ports;
  std::uint8_t          previous{};

  explicit Timing(ClientServices const& source, bool compile = false):
    ports(source), previous(source.enter ? (*source.enter)(compile) : 0) {}

  Timing(Timing const&)                    = delete;
  Timing(Timing&&)                         = delete;
  auto operator=(Timing const&) -> Timing& = delete;
  auto operator=(Timing&&) -> Timing&      = delete;

  ~Timing() {
    if (ports.enter && ports.leave) (*ports.leave)(previous);
  }
};

auto missing(std::wstring const& path) -> std::wstring {
  return L"Cannot open file \"" + PathProperty::reduce_module_directory(path) + L"\"";
}
}  // namespace

auto ScriptClientBase::bindings() -> std::span<function const> { return common_function; }

ScriptClientBase::ScriptClientBase(ClientServices const& services, script::DialectProfile profile):
  services_(services), profile_(services.dialect.value_or(profile)), registry_(profile_.fingerprint()) {
  b_error_          = false;
  engine_           = std::make_unique<ScriptEngineData>();
  machine_          = nullptr;
  client_thread_id_ = 0;
  id_script_        = ID_SCRIPT_FREE;
  value_res_        = value();

  common_data_manager_ = std::make_unique<ScriptCommonDataManager>();
  mt_                  = std::make_unique<ScriptRandom>(services.seed, services.observe);
  add_function<common_function>();
  add_function<common_constants>();
  if (profile_.enabled & (sx | zl)) {
    add_function<standard_function>();
    add_function<standard_constants>();
  }
}

ScriptClientBase::~ScriptClientBase() {
  execution_.reset();
  machine_ = nullptr;
  engine_.reset();
}

void ScriptClientBase::add_function(std::string_view name, callback f, unsigned arguments) {
  func_.emplace_back(name, f, arguments);
  auto key  = signature({&func_.back(), 1});
  registry_ = ::engine::script::fingerprint(std::as_bytes(std::span(&key, 1)), registry_);
}

void ScriptClientBase::report_error(int line, std::wstring const& message) {
  if (b_error_) return;
  b_error_               = true;
  std::wstring error_pos = error_line_source(line);

  client_error_ = engine::runtime::source_error(*engine_->lines.get(), line, message, error_pos);
}

void ScriptClientBase::report_compile_error() {
  if (!engine_ || !engine_->compiled_engine()) return;
  int line = engine_->compiled_engine()->get_error_line();
  report_error(line, engine_->compiled_engine()->get_error_message());
}

void ScriptClientBase::report_machine_error() {
  if (!machine_) return;
  int line = machine_->get_error_line();
  report_error(line, machine_->get_error_message());
}

std::wstring ScriptClientBase::error_line_source(int line) {
  if (line <= 0) return {};
  if (engine_->manifest) {
    engine_->manifest       = false;
    dependency_hash_        = engine_->root_digest;
    compilation_.force_text = true;
    auto const saved        = engine_->lines;
    auto       full         = expand_source(engine_->get_source());
    engine_->lines          = saved;
    if (full.empty()) return {};
    engine_->set_source(std::move(full));
  }
  return engine::script::error_source(engine_->get_source(), line);
}

std::vector<char> ScriptClientBase::expand_source(std::vector<char>& source) {
  Timing                      timer(services_);
  auto*                       files = services_.files;
  engine::runtime::ScriptHost bridge(files);
  ::engine::script::Cache     cache{std::wstring(script::CompiledScript::directory()), dependency_hash_ ^ overlay_key_};
  cache.times    = services_.hooks.observer().times();
  engine_->lines = std::make_unique<engine::script::LineMap>();
  auto result    = bridge.expand(
    *engine_.get(),
    compilation_,
    *engine_->lines.get(),
    {engine_->get_path(), source, std::move(cache), profile_, cache_ != nullptr}
  );
  if (!result) {
    auto& error = result.error();
    if (error.line) {
      engine_->set_source(std::move(error.source));
      report_error(error.line, error.message);
    } else fail(error.message);
    return {};
  }
  return std::move(*result);
}

bool ScriptClientBase::create_engine() {
  Timing timer(services_, true);
  execution_.reset();
  machine_ = nullptr;

  return engine_->build(
    {*get_default_script_type_manager(),
     func_,
     services_.hooks,
     profile_,
     dependency_hash_,
     compilation_.hit,
     services_.hooks.observer().times()}
  );
}

bool ScriptClientBase::set_source_from_file(std::wstring path) {
  Timing timer(services_);
  b_error_ = false;
  client_error_.clear();
  execution_.reset();
  machine_ = nullptr;
  if (path.empty()) return fail(missing(path));
  path          = PathProperty::get_unique(path);
  auto* manager = services_.files;
  if (!manager) return fail(missing(path));
  auto& files = *manager;
  if (cache_ != nullptr) {
    auto                        cached = cache_->find(path, registry_);
    engine::runtime::ScriptHost bridge(&files);
    if (cached != nullptr && bridge.verify(compilation_, *cached.get(), path)) {
      engine_ = std::move(cached);
      return true;
    }
  }
  engine_ = std::make_unique<ScriptEngineData>();
  engine_->set_path(path);
  engine::runtime::IncludeBatch batch;
  auto                          file = files.include(io::utf8_path(path), engine::runtime::ReadMode::raw, batch);
  if (!file) return fail(missing(path));
  if (cache_ == nullptr) return set_source(file->bytes);
  dependency_hash_      = file->hash ^ file->size;
  engine_->root_size    = file->size;
  engine_->get_source() = std::move(file->bytes);
  return true;
}

bool ScriptClientBase::set_source(std::string source) {
  auto vect = std::ranges::to<std::vector<char>>(source);
  return set_source(vect);
}

bool ScriptClientBase::set_source(std::vector<char>& source) {
  b_error_ = false;
  client_error_.clear();
  execution_.reset();
  machine_ = nullptr;
  Timing timer(services_);
  dependency_hash_ = ::engine::script::fingerprint(std::as_bytes(std::span(source))) ^ source.size();
  auto normalized  = engine::script::IncludeExpander::normalize(source);
  if (engine_->compiled_engine() != nullptr || !engine_->get_source().empty()) {
    auto path = engine_->get_path();
    engine_   = std::make_unique<ScriptEngineData>();
    engine_->set_path(path);
  }
  if (normalized.empty()) return fail(L"Invalid text encoding: " + engine_->get_path());
  engine_->converted_root = !std::string_view(source.data(), source.size()).starts_with("\xff\xfe");
  engine_->set_source(std::move(normalized));
  auto& map_line = engine_->lines;
  return map_line->add(
    engine_->get_path(),
    1,
    script::number<int>(static_cast<double>(std::ranges::count(engine_->get_source(), '\n')) + 1)
  );
}

bool ScriptClientBase::compile_source_unit() {
  if (b_error_) return false;
  if (
    cache_ != nullptr
    && engine_->compiled_engine() != nullptr
    && engine_->bindings != registry_
    && !set_source_from_file(engine_->get_path())
  )
    return false;
  if (engine_->compiled_engine() == nullptr) {
    auto ok = compilation_.compile(*engine_.get(), cache_ != nullptr ? registry_ : 0, [&](bool force) {
      auto source = expand_source(engine_->get_source());
      if (b_error_) return false;
      if (force || !compilation_.hit) engine_->set_source(std::move(source));
      return true;
    }, [&] { return create_engine(); });
    if (!ok) return b_error_ ? false : fail(L"Cannot compile " + engine_->get_path());
    if (engine_->compiled_engine()->get_error()) {
      report_compile_error();
      return false;
    }
    if (cache_ && !engine_->used_fallback && !engine_->get_path().empty())
      cache_->publish(engine_->get_path(), engine_);
  }

  auto ok  = execution_.attach(engine_->compiled_engine(), this);
  machine_ = execution_.get();
  if (!machine_) return fail(L"Cannot create virtual machine");
  if (!ok) report_machine_error();
  return ok;
}

bool ScriptClientBase::run_script() {
  if (b_error_ || !machine_) return false;
  if (execution_.run()) return true;
  report_machine_error();
  return false;
}

bool ScriptClientBase::run_script(std::string target) {
  if (b_error_ || !machine_) return false;
  if (!machine_->has_event(target)) {
    std::wstring error;
    error += L"@ not found[" + to_wide(target) + L"]";
    error += L"(イベントが存在しません[" + to_wide(target) + L"])";
    report_error(0, error);
    return false;
  }

  if (execution_.run(target)) return true;
  report_machine_error();
  return false;
}

bool ScriptClientBase::is_event_exists(std::string const& name) {
  if (b_error_ || !machine_) return false;
  return machine_->has_event(name);
}

int ScriptClientBase::thread_count_now() {
  if (machine_ == nullptr) return 0;
  int res = machine_->get_thread_count();
  return res;
}

bool ScriptClientBase::set_argument_value(value v, int index) {
  if (index < 0 || index == std::numeric_limits<int>::max()) return false;
  std::scoped_lock guard(argument_lock_);
  v.publish();
  arguments_[index] = std::move(v);
  argument_count_   = std::max(argument_count_, index + 1);
  return true;
}

value ScriptClientBase::create_real_value(double r) { return value(&script::real_descriptor, r); }

value ScriptClientBase::create_boolean_value(bool b) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_boolean_type(), b);
  return res;
}

value ScriptClientBase::create_string_value(std::string const& s) {
  script_type_manager* script_types = get_default_script_type_manager();
  std::wstring         wstr         = to_wide(s);
  value                res(script_types->get_string_type(), wstr);
  return res;
}

value ScriptClientBase::create_string_value(std::wstring const& s) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), s);
  return res;
}

value ScriptClientBase::create_real_array_value(std::span<double const> list) {
  script_type_manager* script_types = get_default_script_type_manager();
  // The historical empty result carries the empty-string descriptor.
  auto*                type =
    list.empty() ? script_types->get_string_type() : script_types->get_array_type(script_types->get_real_type());
  if (machine_ && list.size() == 2) return machine_->coordinates_.pair(type, list[0], list[1]);
  return value::numbers(type, list);
}

value ScriptClientBase::create_string_array_value(std::vector<std::string>& list) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), std::wstring());
  for (auto const& element: list) {
    value data = create_string_value(element);
    res.append(script_types->get_array_type(script_types->get_string_type()), data);
  }

  return res;
}

value ScriptClientBase::create_string_array_value(std::vector<std::wstring>& list) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), std::wstring());
  for (auto const& element: list) {
    res.append(
      script_types->get_array_type(script_types->get_string_type()), value(script_types->get_string_type(), element)
    );
  }

  return res;
}

value ScriptClientBase::create_value_array_value(std::vector<value>& list) {
  script_type_manager* script_types = get_default_script_type_manager();
  value                res(script_types->get_string_type(), std::wstring());
  auto*                type = script_types->get_array_type(script_types->get_real_type());
  for (auto const& data: list) res.append(type, data);
  return res;
}

bool ScriptClientBase::is_real_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_real_type();
}

bool ScriptClientBase::is_boolean_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_boolean_type();
}

bool ScriptClientBase::is_string_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_string_type();
}

bool ScriptClientBase::is_real_array_value(value& v) {
  if (b_error_) return false;
  if (!v.has_data()) return false;

  script_type_manager* script_types = get_default_script_type_manager();
  return v.get_type() == script_types->get_array_type(script_types->get_real_type());
}

bool ScriptClientBase::check_run_in_main_thread() {
  if (client_thread_id_ == 0 || client_thread_id_ == client_thread_id()) return true;
  report_script_error(L"This function can call in main thread only.\r\n(メインスレッド以外では実行できません。)");
  return false;
}

std::wstring ScriptClientBase::extend_path(std::wstring path) {
  if (!machine_ || !engine_ || !engine_->lines) return path;
  int          line        = machine_->get_current_line();
  std::wstring path_script = std::wstring(compiled_engine()->lines->path_at(line));

  std::ranges::replace(path, L'\\', L'/');
  for (auto pos = path.find(L"./"); pos != path.npos; pos = path.find(L"./", pos + path_script.size()))
    path.replace(pos, 2, path_script);

  return path;
}

// 共通関数：スクリプト引数結果
auto ScriptClientBase::Func_GetScriptArgument(double raw) -> value {
  {
    std::scoped_lock guard(argument_lock_);
    if (raw >= 0 && raw < argument_count_ && raw <= std::numeric_limits<int>::max()) {
      auto it = arguments_.find(static_cast<int>(raw));
      return it == arguments_.end() ? value{} : it->second;
    }
  }
  report_script_error(L"Invalid script argument index.");
  return {};
}

auto ScriptClientBase::Func_GetScriptArgumentCount() -> int {
  std::scoped_lock guard(argument_lock_);
  return argument_count_;
}

auto ScriptClientBase::Func_SetScriptResult(value const& result) -> void {
  result.publish();
  value_res_ = result;
}

auto ScriptClientBase::Func_Min(double x, double y) -> double { return evaluate_numeric(NumericBinding::min, x, y); }

auto ScriptClientBase::Func_Max(double x, double y) -> double { return evaluate_numeric(NumericBinding::max, x, y); }

auto ScriptClientBase::Func_Log(double x) -> double { return evaluate_numeric(NumericBinding::log, x, 0.); }

auto ScriptClientBase::Func_Log10(double x) -> double { return evaluate_numeric(NumericBinding::log10, x, 0.); }

auto ScriptClientBase::Func_Cos(double x) -> double { return evaluate_numeric(NumericBinding::cos, x, 0.); }

auto ScriptClientBase::Func_Sin(double x) -> double { return evaluate_numeric(NumericBinding::sin, x, 0.); }

auto ScriptClientBase::Func_Tan(double x) -> double { return evaluate_numeric(NumericBinding::tan, x, 0.); }

auto ScriptClientBase::Func_Acos(double x) -> double { return evaluate_numeric(NumericBinding::acos, x, 0.); }

auto ScriptClientBase::Func_Asin(double x) -> double { return evaluate_numeric(NumericBinding::asin, x, 0.); }

auto ScriptClientBase::Func_Atan(double x) -> double { return evaluate_numeric(NumericBinding::atan, x, 0.); }

auto ScriptClientBase::Func_Atan2(double x, double y) -> double {
  return evaluate_numeric(NumericBinding::atan2, x, y);
}

auto ScriptClientBase::api_rand(double low, double high) -> double {
  if (!check_run_in_main_thread()) return 0.;
  if (profile_.enabled & sx) ++random_count_;
  return mt_->get_real(low, high);
}

auto ScriptClientBase::Func_ToString(script_machine& vm, value const& input) -> ScriptString {
  auto*      type   = vm.get_engine()->get_string_type();
  auto const points = input.points();
  if (input.get_type() == type && !points.empty() && std::ranges::all_of(points, engine::text::scalar)) return {input};
  return {value(type, input.as_string())};
}

auto ScriptClientBase::Func_IntToString(int number) -> std::wstring { return std::to_wstring(number); }

auto ScriptClientBase::Func_ItoA(int number) -> std::wstring { return std::to_wstring(number); }

auto ScriptClientBase::Func_RtoA(double number) -> std::wstring { return std::format(L"{:.6f}", number); }

auto ScriptClientBase::Func_RtoS(std::wstring const& format, double num) -> std::wstring {
  int  space{}, zero{}, fraction{};
  bool decimal{};
  if (format.size() > 65536) return L"error format";
  for (auto ch: format) {
    if (ch > 127) return L"error format";
    if (ch == L'#') ++space;
    if (ch == L'.' && std::exchange(decimal, true)) return L"error format";
    if (ch == L'0') ++(decimal ? fraction : zero);
  }
  if (!zero && !space) return {};
  auto result =
    zero ? std::format(L"{:0{}.{}f}", num, zero, fraction) : std::format(L"{:{}.{}f}", num, space, fraction);

  // Woo's CRT rounds exact decimal ties away from zero. If |num| * 2^(p+1)
  // is an odd integer m, the scaled decimal is m * 5^p / 2. Since 5^p is
  // 1 modulo 4, only m = 1 (mod 4) rounded down to an even last digit.
  // A tie cannot require more than the binary significand's precision.
  if (num != 0 && std::isfinite(num)) {
    int        exponent{};
    auto const mantissa = std::frexp(std::abs(num), &exponent);
    auto const bits     = exponent + fraction + 1;
    if (bits > 0 && bits <= std::numeric_limits<double>::digits && std::fmod(std::ldexp(mantissa, bits), 4.0) == 1.0)
      ++result.back();
  }
  return result;
}

auto ScriptClientBase::Func_VtoS(std::wstring const& format, value const& input) -> std::wstring {
  std::wstring_view pattern = format;
  bool              left    = pattern.starts_with(L'-');
  if (left) pattern.remove_prefix(1);
  bool pad  = !left && pattern.starts_with(L'0');
  auto read = [&]() -> int {
    int n{};
    while (!pattern.empty() && pattern.front() >= L'0' && pattern.front() <= L'9') {
      n = n * 10 + static_cast<int>(pattern.front() - L'0');
      if (n > 65536) return -1;
      pattern.remove_prefix(1);
    }
    return n;
  };
  int width     = read();
  int precision = -1;
  if (width < 0) return L"error format";
  if (pattern.starts_with(L'.')) {
    pattern.remove_prefix(1);
    precision = read();
    if (precision < 0) return L"error format";
  }
  if (pattern.empty()) return {};
  if (pattern == L"f") {
    if (precision < 0) precision = 6;
    if (left) return std::format(L"{:<{}.{}f}", input.as_real(), width, precision);
    if (pad) return std::format(L"{:0{}.{}f}", input.as_real(), width, precision);
    return std::format(L"{:{}.{}f}", input.as_real(), width, precision);
  }
  if (pattern == L"s") {
    auto bytes = to_mbcs(input.as_string());
    if (precision >= 0 && std::cmp_less(precision, bytes.size())) bytes.resize(static_cast<unsigned>(precision));
    if (std::cmp_greater(width, bytes.size()))
      bytes.insert(left ? bytes.size() : 0, static_cast<unsigned>(width) - bytes.size(), ' ');
    return to_wide(bytes);
  }
  if (pattern != L"d") return L"error format";
  auto n   = script::number<int>(input.as_real());
  auto str = std::to_wstring(n);
  if (precision == 0 && n == 0) str.clear();
  auto digits = str.size() - static_cast<unsigned>(n < 0);
  if (std::cmp_greater(precision, digits))
    str.insert(static_cast<unsigned>(n < 0), static_cast<unsigned>(precision) - digits, L'0');
  if (std::cmp_greater(width, str.size())) {
    bool zeros = pad && precision < 0;
    str.insert(
      left ? str.size() : static_cast<unsigned>(zeros && n < 0),
      static_cast<unsigned>(width) - str.size(),
      zeros ? L'0' : L' '
    );
  }
  return str;
}

auto ScriptClientBase::Func_AtoI(std::wstring const& text) -> int { return utility::number<int>(text); }

auto ScriptClientBase::Func_AtoR(std::wstring const& text) -> double { return utility::number<double>(text); }

auto ScriptClientBase::Func_TrimString(std::wstring const& text) -> std::wstring {
  return text::trim_legacy_wide(text);
}

auto ScriptClientBase::Func_SplitString(std::wstring const& text, std::wstring const& delimiter)
  -> std::vector<std::wstring> {
  return utility::split(text, delimiter);
}

auto ScriptClientBase::Func_GetModuleDirectory() -> std::wstring { return PathProperty::get_module_directory(); }

auto ScriptClientBase::Func_GetMainScriptDirectory() -> std::wstring {
  return PathProperty::get_file_directory(compiled_engine()->get_path());
}

auto ScriptClientBase::Func_GetCurrentScriptDirectory(script_machine& vm) -> ScriptString {
  auto&      cache = directory_cache_;
  auto const line  = vm.get_current_line();
  auto*      map   = engine_->lines.get();
  if (map == cache.map.get() && line >= cache.first && line <= cache.last) return {cache.directory};

  auto const entry = map->lookup(line);
  value      directory(
    vm.get_engine()->get_string_type(),
    PathProperty::get_file_directory(
      profile_.semantics.current_dir == ::engine::script::CurrentDirMode::root_script ? std::wstring(map->root_path())
                                                                                      : entry.path_
    )
  );
  directory.publish();
  cache = {engine_->lines, entry.line_start_, entry.line_end_, std::move(directory)};
  return {cache.directory};
}

auto ScriptClientBase::Func_GetFileDirectory(std::wstring const& path) -> std::wstring {
  return PathProperty::get_file_directory(path);
}

auto ScriptClientBase::Func_GetFilePathList(std::wstring const& path) -> std::vector<std::wstring> {
  return script_listing(PathProperty::get_file_directory(path), false);
}

auto ScriptClientBase::Func_GetDirectoryList(std::wstring const& path) -> std::vector<std::wstring> {
  return script_listing(PathProperty::get_file_directory(path), true);
}

auto ScriptClientBase::Func_GetCurrentDateTimeS() -> std::wstring { return local_datetime(); }

auto ScriptClientBase::Func_WriteLog(std::wstring const& message) -> void {
  if (services_.log) (*services_.log)(message);
}

auto ScriptClientBase::Func_RaiseError(std::wstring const& message) -> void { report_script_error(message); }

auto ScriptClientBase::Func_SetDefaultCommonDataArea(std::wstring const& area) -> void {
  common_data_manager_->set_default_area_name(script::common_key(area));
}

auto ScriptClientBase::Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void {
  common_data_manager_->access<false, true>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value {
  return common_data_manager_->access<false, false>(vm, {nullptr, key, input});
}

auto ScriptClientBase::Func_ClearCommonData() -> void {
  auto&            manager = *get_common_data_manager();
  std::scoped_lock guard(manager.get_lock());
  if (auto* data = manager.default_area()) data->clear_contents();
}

auto ScriptClientBase::Func_DeleteCommonData(value const& key) -> void {
  auto&            manager = *get_common_data_manager();
  std::scoped_lock guard(manager.get_lock());
  if (auto* data = manager.default_area()) data->delete_value(manager.intern_name(key));
}

auto
ScriptClientBase::api_set_area_common_data(script_machine& vm, value const& area, value const& key, value const& input)
  -> void {
  common_data_manager_->access<true, true>(vm, {&area, key, input});
}

auto
ScriptClientBase::api_get_area_common_data(script_machine& vm, value const& area, value const& key, value const& input)
  -> value {
  return common_data_manager_->access<true, false>(vm, {&area, key, input});
}

auto ScriptClientBase::Func_ClearAreaCommonData(std::wstring const& area) -> void {
  auto data = common_data_manager_->get_data(script::common_key(area));
  if (data != nullptr) data->clear_contents();
}

auto ScriptClientBase::Func_DeleteAreaCommonData(std::wstring const& area, value const& key) -> void {
  auto data = common_data_manager_->get_data(script::common_key(area));
  if (data != nullptr) data->delete_value(script::common_key(key.as_string()));
}

auto ScriptClientBase::Func_CreateCommonDataArea(std::wstring const& area) -> void {
  common_data_manager_->create_area(script::common_key(area));
}

auto ScriptClientBase::Func_CopyCommonDataArea(std::wstring const& dst, std::wstring const& src) -> void {
  common_data_manager_->copy_area(script::common_key(dst), script::common_key(src));
}

auto ScriptClientBase::Func_IsCommonDataAreaExists(std::wstring const& area) -> bool {
  return common_data_manager_->is_exists(script::common_key(area));
}

auto ScriptClientBase::Func_GetCommonDataAreaKeyList() -> std::vector<std::wstring> {
  return common_data_manager_->get_key_list()
       | std::views::transform(script::common_name)
       | std::ranges::to<std::vector>();
}

auto ScriptClientBase::Func_GetCommonDataValueKeyList(std::wstring const& area) -> std::vector<std::wstring> {
  auto data = common_data_manager_->get_data(script::common_key(area));
  if (!data) return {};
  return data->get_key_list() | std::views::transform(script::common_name) | std::ranges::to<std::vector>();
}

InternedKey const& ScriptCommonDataManager::intern_key(value const& key) {
  auto           text = key.points();
  std::u32string converted;
  if (text.empty()) {
    auto              source = key.as_string();
    std::wstring_view rest   = source;
    while (!rest.empty()) converted.push_back(engine::text::take_point(rest));
    text = converted;
  }
  auto        hint   = key.hint();
  auto const& cached = intern(text, hint, [&] { return script::common_key(key.as_string()); });
  if (hint != cached.slot) key.remember(static_cast<std::uint32_t>(cached.slot));
  return cached;
}

ScriptCommonData::~ScriptCommonData() = default;

ScriptCommonDataManager::~ScriptCommonDataManager() = default;

bool ScriptCommonData::read_record(RecordBuffer& record, bool replay) {
  auto values = engine::runtime::read_common(record, *ScriptClientBase::get_default_script_type_manager(), replay);
  if (!values) return false;
  std::scoped_lock guard(*gate_);
  tokens_.clear();
  fields_.replace(std::move(*values));
  gate_->invalidate();
  return true;
}

bool ScriptCommonData::write_record(RecordBuffer& record) {
  std::scoped_lock guard(*gate_);
  return engine::runtime::write_common(record, fields_.rows());
}
}  // namespace engine::runtime

engine::runtime::ScriptCommonDataManager::ScriptCommonDataManager(std::uint64_t main_thread_id):
  main_thread_id_(main_thread_id) {}

void engine::runtime::ScriptCommonDataManager::clear_contents() { clear(); }

void engine::runtime::ScriptCommonDataManager::create_area(std::string const& name) { create(name); }

void engine::runtime::ScriptCommonDataManager::copy_area(std::string const& dest, std::string const& src) {
  copy({dest, src});
}

namespace engine::runtime {
auto ScriptCommonDataManager::load_handle(std::string const& name, std::string const& key, value const* initial)
  -> std::int64_t {
  std::lock_guard lock(gate());
  auto area = get(name);
  if (!area) return 0;
  if (!area->contains(key)) {
    if (!initial) return 0;
    area->set(key, *initial);
  }
  if (auto it = area->tokens_.find(key); it != area->tokens_.end()) return it->second;
  std::size_t index{};
  for (; index < slots_.size(); ++index) {
    auto& slot = slots_[index];
    auto old = slot.area.lock();
    if (!old || old != get(slot.name) || !old->tokens_.contains(slot.key)) break;
  }
  if (index >= 0xffffffffu) return 0;
  if (index == slots_.size()) slots_.emplace_back();
  static std::atomic<std::uint64_t> generation{1};
  auto gen = generation.fetch_add(1, std::memory_order_relaxed);
  if (gen > 0x7fffffff) return 0;
  auto token = (gen << 32) | (index + 1);
  slots_[index] = {area, name, key, token};
  area->tokens_[key] = token;
  return static_cast<std::int64_t>(token);
}

auto ScriptCommonDataManager::access_handle(std::int64_t id, value* read, value const* write) -> bool {
  std::lock_guard lock(gate());
  auto index = static_cast<std::uint32_t>(id) - 1u;
  if (index >= slots_.size()) return false;
  auto const& slot = slots_[index];
  if (slot.token != static_cast<std::uint64_t>(id)) return false;
  auto area = slot.area.lock();
  if (!area || area != get(slot.name)) return false;
  auto it = area->tokens_.find(slot.key);
  if (it == area->tokens_.end() || it->second != slot.token || !area->contains(slot.key)) return false;
  if (read) *read = area->get(slot.key);
  if (write) area->set(slot.key, *write);
  return true;
}

namespace {
using Node = record::CommonValue;

// Common keys still use the legacy CP932 or escaped Unicode key scheme.
auto area_key(std::string_view key) -> std::string {
  return script::common_key(script::to_script_text(key));
}

auto point_string(auto& types, std::u32string_view input) -> value {
  auto* type = types.get_string_type();
  auto result = value::from_cell(script::Value::sequence(type));
  for (auto ch : input) result.append(type, value{types.get_char_type(), ch});
  return result;
}

auto to_node(value const& v, unsigned depth, unsigned& budget) -> std::optional<Node> {
  if (!depth || !budget || !v.has_data()) return {};
  --budget;
  if (v.is_integer()) return Node{v.as_int()};
  if (v.numeric()) return Node{v.as_real()};
  if (!v.owns_array()) {
    if (v.get_type() == &script::char_descriptor) {
      if (v.as_char() > 0xffff || !text::scalar(v.as_char())) return {};
      return Node{static_cast<std::uint16_t>(v.as_char())};
    }
    return Node{v.as_boolean()};
  }
  std::vector<Node> list;
  if (v.get_type()->get_element() == &script::char_descriptor) {
    // Script strings use Unicode scalars internally. Native files count UTF-16 units.
    auto unit = [&](std::uint16_t ch) { list.push_back(Node{ch}); };
    for (auto ch : v.points()) {
      if (!text::scalar(ch) || !budget) return {};
      --budget;
      if (ch <= 0xffff) unit(static_cast<std::uint16_t>(ch));
      else {
        if (!budget) return {};
        --budget;
        ch -= 0x10000;
        unit(static_cast<std::uint16_t>(0xd800 + (ch >> 10)));
        unit(static_cast<std::uint16_t>(0xdc00 + (ch & 0x3ff)));
      }
    }
    return Node{std::move(list)};
  }
  for (unsigned i{}; i < v.length_as_array(); ++i) {
    auto item = to_node(v.index_as_array(i), depth - 1, budget);
    if (!item) return {};
    list.push_back(std::move(*item));
  }
  return Node{std::move(list)};
}

auto from_node(script_type_manager& types, Node const& node) -> value {
  auto const& data = node.value;
  switch (data.index()) {
    case 0: return value::integer(std::get<0>(data));
    case 1: return {types.get_real_type(), std::get<1>(data)};
    case 2: return {types.get_char_type(), static_cast<char32_t>(std::get<2>(data))};
    case 3: return {types.get_boolean_type(), std::get<3>(data)};
    default: {
      auto const& list = std::get<4>(data);
      if (!list.empty() && std::ranges::all_of(list, [](auto const& v) { return v.value.index() == 2; })) {
        std::u32string points;
        points.reserve(list.size());
        for (std::size_t i{}; i < list.size(); ++i) {
          char32_t ch = std::get<2>(list[i].value);
          if (ch >= 0xd800 && ch <= 0xdbff) {
            if (++i == list.size()) return {};
            auto low = std::get<2>(list[i].value);
            if (low < 0xdc00 || low > 0xdfff) return {};
            ch = 0x10000 + ((ch - 0xd800) << 10) + low - 0xdc00;
          }
          if (!text::scalar(ch)) return {};
          points.push_back(ch);
        }
        return point_string(types, points);
      }
      auto first = list.empty() ? value{} : from_node(types, list.front());
      auto* type = types.get_array_type(list.empty() ? nullptr : first.get_type());
      auto result = value::from_cell(script::Value::sequence(type));
      for (std::size_t i{}; i < list.size(); ++i) {
        auto item = i ? from_node(types, list[i]) : first;
        if (!item.has_data()) return {};
        result.append(type, item);
      }
      return result;
    }
  }
}
}  // namespace

bool ScriptClientBase::common_file(std::string_view area, std::string_view path, bool save) {
  constexpr std::string_view magic{"DNHCDR\0\0", 8};
  if (path.empty() || path.contains('\0')) return false;
  auto name = area_key(area);
  auto& manager = *common_data_manager_;
  if (save) {
    bool wide = profile_.active == script::Dialect::zlabel;
    record::UntypedRecordFile data{.version = wide ? 0x26d0010004000000ULL : 0x026d0005ULL,
                                    .entries = {}, .version_bytes = wide ? 8u : 4u};
    {
      std::lock_guard lock(manager.gate());
      auto src = manager.get_data(name);
      if (!src) return false;
      unsigned budget = 1u << 20;
      for (auto const& key : src->get_key_list()) {
        auto item = src->get_value(key);
        auto& entry = data.entries.emplace_back(key, std::vector<char>{});
        if (!item.has_data()) continue;
        auto node = to_node(item, 64, budget);
        if (!node) return false;
        auto encoded = record::encode_common(*node);
        if (!encoded) return false;
        entry.data = std::move(*encoded);
      }
    }
    auto encoded = record::encode_untyped_record(data, magic);
    if (!encoded) return false;
    std::error_code ec;
    auto native = io::native_path(path);
    auto parent = std::filesystem::path(native).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    return !ec && io::atomic_write(native, std::as_bytes(std::span(*encoded)), true, {}, {}).has_value();
  }
  auto data = record::read_untyped_record(path, magic);
  auto dest = manager.make_area();
  if (!data) {
    RecordBuffer classic;
    if (!classic.read_from_file(path) || !dest->read_record(classic)) return false;
  } else {
    for (auto const& [key, bytes] : data->entries) {
      value item;
      if (!bytes.empty()) {
        auto node = record::decode_common(bytes);
        if (!node) return false;
        item = from_node(*get_default_script_type_manager(), *node);
        if (!item.has_data()) return false;
      }
      dest->set_value(key, std::move(item));
    }
  }
  manager.set_data(name, std::move(dest));
  return true;
}

namespace {
// Use the upstream C-locale classification independently of the host locale.
namespace ascii {
constexpr bool upper(char32_t c) { return c >= 'A' && c <= 'Z'; }
constexpr bool lower(char32_t c) { return c >= 'a' && c <= 'z'; }
constexpr bool alpha(char32_t c) { return upper(c) || lower(c); }
constexpr bool digit(char32_t c) { return c >= '0' && c <= '9'; }
constexpr bool alnum(char32_t c) { return alpha(c) || digit(c); }
constexpr bool space(char32_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
constexpr char32_t to_lower(char32_t c) { return upper(c) ? c + ('a' - 'A') : c; }
constexpr char32_t to_upper(char32_t c) { return lower(c) ? c - ('a' - 'A') : c; }
constexpr bool hex(char32_t c) { return digit(c) || (to_lower(c) >= 'a' && to_lower(c) <= 'f'); }
}  // namespace ascii

// Script patterns cannot throw through the VM. Bound both recursion and search work.
class Pattern {
  using Text = std::u32string_view;
  using Range = std::pair<char32_t, char32_t>;
  using Groups = std::vector<Text>;
  struct Atom {
    char32_t kind{};
    bool negate{}, lazy{};
    unsigned capture{}, min{1}, max{1};
    std::vector<Range> ranges;
    std::vector<std::vector<Atom>> alternatives;
  };
  Text source_, input_;
  std::size_t cursor_{};
  unsigned captures_{}, fuel_{2'000'000};
  bool valid_{true};
  Atom root_;

  char32_t peek() const { return cursor_ < source_.size() ? source_[cursor_] : 0; }
  char32_t next() {
    if (cursor_ == source_.size()) { valid_ = false; return 0; }
    return source_[cursor_++];
  }
  bool take(char32_t ch) {
    if (peek() != ch) return false;
    ++cursor_;
    return true;
  }
  unsigned count() {
    unsigned n{};
    if (!ascii::digit(peek())) valid_ = false;
    while (peek() >= U'0' && peek() <= U'9') {
      if (n > 100000) { valid_ = false; return 0; }
      n = n * 10 + next() - U'0';
    }
    return n;
  }
  void character(Atom& atom) {
    auto ch = next();
    if (ch == U'\\') {
      ch = next();
      if (Text{U"dDsSwW"}.contains(ch)) {
        bool invert = ascii::upper(ch);
        auto c = ascii::to_lower(ch);
        auto test = [&](char32_t v) {
          return (c == U'd' ? v >= '0' && v <= '9' : c == U'w' ? word(v) : bool(ascii::space(v))) != invert;
        };
        constexpr unsigned limit = 128;
        for (unsigned i{}; i < limit;) {
          if (!test(static_cast<char32_t>(i))) { ++i; continue; }
          auto first = i++;
          while (i < limit && test(static_cast<char32_t>(i))) ++i;
          atom.ranges.emplace_back(first, i - 1);
        }
        if (invert) atom.ranges.emplace_back(limit, 0x10ffff);
        return;
      }
      if (ch == 'n') ch = '\n';
      else if (ch == 't') ch = '\t';
      else if (ch == 'r') ch = '\r';
      else if (ch == 'u' || ch == 'x') {
        int digits = ch == 'u' ? 4 : 2;
        ch = 0;
        while (digits--) {
          auto d = next();
          if (!ascii::hex(d)) { valid_ = false; return; }
          ch = static_cast<char32_t>(16 * ch + (d <= '9' ? d - '0' : ascii::to_lower(d) - 'a' + 10));
        }
      }
    }
    atom.ranges.emplace_back(ch, ch);
  }
  static bool word(char32_t c) { return c == '_' || (c < 128 && ascii::alnum(c)); }

  void parse(Atom& group, unsigned depth) {
    if (depth > 32) { valid_ = false; return; }
    do {
      auto& row = group.alternatives.emplace_back();
      while (valid_ && peek() && peek() != ')' && peek() != '|') {
        auto& atom = row.emplace_back();
        if (take('(')) {
          atom.kind = '(';
          if (take('?')) {
            if (!take(':')) {
              atom.kind = next();
              if (atom.kind != '=' && atom.kind != '!') valid_ = false;
            }
          } else atom.capture = ++captures_;
          parse(atom, depth + 1);
          if (!take(')')) valid_ = false;
        } else if (take('[')) {
          atom.negate = take('^');
          while (valid_ && peek() && peek() != ']') {
            character(atom);
            if (valid_ && peek() == '-' && source_.substr(cursor_, 2) != U"-]") {
              ++cursor_;
              auto first = atom.ranges.back().first;
              character(atom);
              if (atom.ranges.back().second < first) valid_ = false;
              atom.ranges.back().first = first;
            }
          }
          if (!take(']')) valid_ = false;
        } else if (Text{U"^$."}.contains(peek())) atom.kind = next();
        else if (Text{U"*+?{"}.contains(peek())) { valid_ = false; return; }
        else if (source_.substr(cursor_, 2) == U"\\b" || source_.substr(cursor_, 2) == U"\\B") {
          ++cursor_;
          atom.kind = next();
        } else if (peek() == U'\\' && cursor_ + 1 < source_.size()
                   && source_[cursor_ + 1] >= '1' && source_[cursor_ + 1] <= '9') {
          ++cursor_;
          atom.kind = 'R';
          atom.capture = count();
          if (!atom.capture || atom.capture > captures_) valid_ = false;
        } else character(atom);
        if (take('*')) { atom.min = 0; atom.max = 1u << 30; }
        else if (take('+')) atom.max = 1u << 30;
        else if (take('?')) atom.min = 0;
        else if (take('{')) {
          atom.min = count();
          atom.max = take(',') ? (peek() == '}' ? 1u << 30 : count()) : atom.min;
          if (!take('}') || atom.min > atom.max) valid_ = false;
        } else continue;
        atom.lazy = take('?');
      }
    } while (valid_ && take('|'));
  }

  using Done = std::function_ref<bool(std::size_t)>;
  bool accepts(Atom const& atom, std::size_t pos) const {
    auto ch = input_[pos];
    if (atom.kind == '.') return ch != '\n' && ch != '\r';
    return atom.negate != std::ranges::any_of(atom.ranges, [&](auto range) {
      return ch >= range.first && ch <= range.second;
    });
  }

  bool match(std::span<Atom const> row, std::size_t pos, Groups& groups, Done done, unsigned depth, unsigned n = 0) {
    if (!valid_ || !fuel_ || depth > 256) return valid_ = false;
    --fuel_;
    if (row.empty()) return done(pos);
    auto const& atom = row.front();
    auto rest = [&](std::size_t end) { return match(row.subspan(1), end, groups, done, depth + 1); };
    if (atom.kind == '^') return !pos && rest(pos);
    if (atom.kind == '$') return pos == input_.size() && rest(pos);
    if (atom.kind == 'b' || atom.kind == 'B') {
      bool boundary = (pos && word(input_[pos - 1])) != (pos < input_.size() && word(input_[pos]));
      return boundary == (atom.kind == 'b') && rest(pos);
    }
    if (atom.kind == '=' || atom.kind == '!') {
      for (auto const& branch : atom.alternatives)
        if (match(branch, pos, groups, [](std::size_t) { return true; }, depth + 1))
          return atom.kind == '=' && rest(pos);
      return atom.kind == '!' && rest(pos);
    }
    if (atom.kind == '(') {
      if (atom.lazy && n >= atom.min && rest(pos)) return true;
      if (n < atom.max) {
        auto saved = groups;
        auto resume = [&](std::size_t end) {
          if (atom.capture) groups[atom.capture] = input_.substr(pos, end - pos);
          if (end == pos) return n + 1 >= atom.min && rest(end);
          return match(row, end, groups, done, depth + 1, n + 1);
        };
        for (auto const& branch : atom.alternatives) {
          if (match(branch, pos, groups, resume, depth + 1)) return true;
          groups = saved;
        }
      }
      return !atom.lazy && n >= atom.min && rest(pos);
    }
    auto reference = atom.kind == 'R' ? groups[atom.capture] : Text{};
    auto width = atom.kind == 'R' ? reference.size() : 1;
    if (!width) return (reference.data() || !atom.min) && rest(pos);
    unsigned repeats{};
    auto end = pos;
    while (repeats < atom.max && width <= input_.size() - end) {
      if (width > fuel_) return valid_ = false;
      fuel_ -= static_cast<unsigned>(width);
      if (atom.kind == 'R' ? input_.substr(end, width) != reference : !accepts(atom, end)) break;
      if (atom.lazy && repeats >= atom.min && rest(end)) return true;
      end += width;
      ++repeats;
    }
    if (repeats < atom.min) return false;
    if (atom.lazy) return rest(end);
    while (valid_) {
      if (rest(end)) return true;
      if (repeats == atom.min) break;
      --repeats;
      end -= width;
    }
    return false;
  }

 public:
  Pattern(Text pattern, Text input): source_(pattern), input_(input) {
    if (source_.size() > 4096) valid_ = false;
    parse(root_, 0);
    valid_ = valid_ && cursor_ == source_.size() && captures_ < 128;
  }

  bool search(std::size_t start, auto&& found) {
    Groups groups(captures_ + 1);
    for (auto i = start; valid_ && i <= input_.size(); ++i) {
      for (auto const& row : root_.alternatives) {
        std::ranges::fill(groups, Text{});
        auto accept = [&](std::size_t end) {
          groups[0] = input_.substr(i, end - i);
          found(i, end, groups);
          return true;
        };
        if (match(row, i, groups, accept, 0)) return true;
      }
    }
    return false;
  }
  bool valid() const { return valid_; }
};

double normalized(double angle, double period) {
  auto r = std::fmod(angle, period);
  return r < 0 ? r + period : r;
}

double delta_angle(double start, double end, double period) {
  auto delta = normalized(end - start, period);
  return delta > period / 2 ? delta - period : delta;
}

double ease(double t, std::int64_t mode) {
  switch (mode) {
    case 1: return t * t * (3 - 2 * t);
    case 2: return t * t * t * (t * (6 * t - 15) + 10);
    case 3: return t * t;
    case 4: return 1 - (1 - t) * (1 - t);
    default: return t;
  }
}
}  // namespace

auto ScriptClientBase::standard(std::string_view name, script_machine& vm, std::span<value const> a) -> value {
  auto* engine = vm.get_engine();
  auto real = [&](double n) { return value{engine->get_real_type(), n}; };
  auto boolean = [&](bool v) { return value{engine->get_boolean_type(), v}; };
  auto string = [&](std::string_view v) { return value{engine->get_string_type(), v}; };
  auto codepoints = [](value const& v) {
    if (!v.points().empty()) return std::u32string{v.points()};
    if (v.owns_array() && !v.length_as_array()) return std::u32string{};
    auto formatted = value{ScriptClientBase::get_default_script_type_manager()->get_string_type(), v.utf8()};
    return std::u32string{formatted.points()};
  };
  auto integer = [](std::int64_t n) { return value::integer(n); };
  auto list = [&](script::TypeData* type, auto const& cells) {
    auto* descriptor = engine->get_array_type(type);
    auto result = value::from_cell(script::Value::sequence(descriptor));
    for (auto const& cell : cells) result.append(descriptor, cell);
    return result;
  };
  auto pair = [&](double u, double v) { return list(engine->get_real_type(), std::array{real(u), real(v)}); };
  auto bad = [&]() -> value {
    vm.raise_error(script::to_script_text("Invalid standard library argument"));
    return {};
  };
  auto number = [&](unsigned i) { return i < a.size() ? a[i].as_real() : 0.; };
  constexpr auto pi = std::numbers::pi;
  constexpr auto tau = 2 * pi;
  constexpr auto rad = pi / 180;
  constexpr std::int64_t bound = 1 << 20;
  auto period = name.ends_with('R') ? tau : 360.;
  auto x = number(0), y = number(1), z = number(2), w = number(3);
  if (name == "Float_IsNan") return boolean(std::isnan(x));
  if (name == "Float_IsInf") return boolean(std::isinf(x));
  if (name == "Float_Classify")
    return integer(std::fpclassify(x));
  if (name == "min") return real(std::min(x, y));
  if (name == "max") return real(std::max(x, y));
  if (name == "Float_GetSign") return real(std::signbit(x) ? -1. : 1.);
  if (name == "Float_CopySign") return real(std::copysign(x, y));
  if (name == "clamp") return real(std::min(std::max(x, y), z));
  if (name == "logn") return real(std::log(x) / std::log(y));
  if (name == "nroot") return real(y == 0 ? 1. : std::pow(x, 1. / y));
  if (name == "gamma") return real(std::tgamma(x));
  if (name == "ToDegrees") return real(x / rad);
  if (name == "ToRadians") return real(x * rad);
  if (name == "triangular") return real(x * (x + 1.) / 2.);
  if (name == "tetrahedral") return real(x * (x + 1.) * (x + 2.) / 6.);
  if (name == "hypot") return real(std::hypot(x, y));
  if (name == "cas") return real(std::cos(x * rad) + std::sin(x * rad));
  if (name == "rcas") return real(std::cos(x) + std::sin(x));
  if (name == "ratan2") return real(std::atan2(x, y));
  if (name == "sqrt") return real(std::sqrt(x));
  if (name == "cbrt") return real(std::cbrt(x));
  if (name == "log2") return real(std::log2(x));
  if (name == "exp") return real(std::exp(x));
  if (name == "erf") return real(std::erf(x));
  if (name == "sinh") return real(std::sinh(x));
  if (name == "cosh") return real(std::cosh(x));
  if (name == "tanh") return real(std::tanh(x));
  if (name == "asinh") return real(std::asinh(x));
  if (name == "acosh") return real(std::acosh(x));
  if (name == "atanh") return real(std::atanh(x));
  if (name == "rcos") return real(std::cos(x));
  if (name == "racos") return real(std::acos(x));
  if (name == "sec") return real(1. / std::cos(x * rad));
  if (name == "asec") return real(std::acos(1. / x) / rad);
  if (name == "rsec") return real(1. / std::cos(x));
  if (name == "rasec") return real(std::acos(1. / x));
  if (name == "sech") return real(1. / std::cosh(x));
  if (name == "asech") return real(std::acosh(1. / x));
  if (name == "rsin") return real(std::sin(x));
  if (name == "rasin") return real(std::asin(x));
  if (name == "csc") return real(1. / std::sin(x * rad));
  if (name == "acsc") return real(std::asin(1. / x) / rad);
  if (name == "rcsc") return real(1. / std::sin(x));
  if (name == "racsc") return real(std::asin(1. / x));
  if (name == "csch") return real(1. / std::sinh(x));
  if (name == "acsch") return real(std::asinh(1. / x));
  if (name == "rtan") return real(std::tan(x));
  if (name == "ratan") return real(std::atan(x));
  if (name == "cot") return real(1. / std::tan(x * rad));
  if (name == "acot") return real(std::atan(1. / x) / rad);
  if (name == "rcot") return real(1. / std::tan(x));
  if (name == "racot") return real(std::atan(1. / x));
  if (name == "coth") return real(1. / std::tanh(x));
  if (name == "acoth") return real(std::atanh(1. / x));
  if (name == "Kinematic_U_VAD") return real(std::sqrt(x * x - 2 * y * z));
  if (name == "Kinematic_U_VAT") return real(x - y * z);
  if (name == "Kinematic_U_VDT") return real(2 * y / z - x);
  if (name == "Kinematic_U_ADT") return real(y / z - x * z / 2);
  if (name == "Kinematic_V_UAD") return real(std::sqrt(x * x + 2 * y * z));
  if (name == "Kinematic_V_UAT") return real(x + y * z);
  if (name == "Kinematic_V_UDT") return real(2 * y / z - x);
  if (name == "Kinematic_V_ADT") return real(y / z + x * z / 2);
  if (name == "Kinematic_A_UVD") return real((y * y - x * x) / (2 * z));
  if (name == "Kinematic_A_UVT") return real((y - x) / z);
  if (name == "Kinematic_A_UDT") return real(2 * (y - x * z) / (z * z));
  if (name == "Kinematic_A_VDT") return real(2 * (x * z - y) / (z * z));
  if (name == "Kinematic_D_UVA") return real((y * y - x * x) / (2 * z));
  if (name == "Kinematic_D_UVT") return real(z / 2 * (x + y));
  if (name == "Kinematic_D_UAT") return real(x * z + y * z * z / 2);
  if (name == "Kinematic_D_VAT") return real(x * z - y * z * z / 2);
  if (name == "Kinematic_T_UVA") return real((y - x) / z);
  if (name == "Kinematic_T_UVD") return real(2 * z / (x + y));
  if (name == "Kinematic_T_UAD") return real((-x + std::sqrt(x * x + 2 * y * z)) / y);
  if (name == "Kinematic_T_VAD") return real((x - std::sqrt(x * x - 2 * y * z)) / y);
  if (name == "nsimplex") {
    auto size = std::max<std::int64_t>(0, a[1].as_int());
    if (size > bound) return bad();
    double product = 1;
    for (std::int64_t i{}; i < size; ++i) product *= x + static_cast<double>(i);
    return real(product / std::tgamma(static_cast<double>(size) + 1));
  }
  if (name.starts_with("NormalizeAngle")) return real(normalized(x, period));
  if (name.starts_with("ReflectAngle")) return real(normalized(2 * y - x, period));
  if (name.starts_with("AngularDistance")) return real(delta_angle(x, y, period));
  if (name.ends_with("sincos") || name.ends_with("cossin")) {
    double angle = name.starts_with('r') ? x : x * rad;
    auto s = std::sin(angle), c = std::cos(angle);
    return name.ends_with("cossin") ? pair(c, s) : pair(s, c);
  }
  if (name == "distance") return real(std::hypot(z - x, w - y));
  if (name == "distancesq") return real((z - x) * (z - x) + (w - y) * (w - y));
  if (name.ends_with("dottheta")) return real(std::atan2(w - y, z - x) / (name == "rdottheta" ? 1. : rad));
  if (name.starts_with("PolarToCartesian")) {
    auto d = name.ends_with('R') ? y : y * rad;
    return pair(x * std::cos(d), x * std::sin(d));
  }
  if (name.starts_with("CartesianToPolar"))
    return pair(std::hypot(x, y), std::atan2(y, x) / (name.ends_with('R') ? 1. : rad));
  if (name == "Rotate2D") {
    double c = std::cos(z * rad), s = std::sin(z * rad), oy = number(4);
    return pair(w + (x - w) * c - (y - oy) * s, oy + (x - w) * s + (y - oy) * c);
  }
  if (name == "Rotate3D") {
    double cx = std::cos(-w * rad), ax = std::sin(-w * rad);
    double cy = std::cos(-number(4) * rad), ay = std::sin(-number(4) * rad);
    double cz = std::cos(-number(5) * rad), az = std::sin(-number(5) * rad);
    auto ox = number(6), oy = number(7), oz = number(8);
    x -= ox;
    y -= oy;
    z -= oz;
    return list(engine->get_real_type(), std::array{
      real(ox + x * (cy * cz - ax * ay * az) + y * (cy * az + ax * ay * cz) - z * cx * ay),
      real(oy - x * cx * az + y * cx * cz + z * ax),
      real(oz + x * (ay * cz + ax * cy * az) + y * (ay * az - ax * cy * cz) + z * cx * cy)});
  }

  if (name.starts_with("Interpolate_")) {
    if (name == "Interpolate_Modulate" || name == "Interpolate_Overshoot") {
      double freq = name.ends_with("Modulate") ? tau : pi;
      return real(x + (w + std::sin(freq * w) * z / freq) * (y - x));
    }
    if (name == "Interpolate_QuadraticBezier")
      return real(x * (1 - w) * (1 - w) + w * (y * w + 2 * z * (1 - w)));
    if (name == "Interpolate_CubicBezier") {
      // Both upstream branches square the first control here.
      auto t = number(4), u = 1 - t;
      return real(x * u * u * u + t * (y * t * t + z * z * w * 3 * u * u));
    }
    if (name == "Interpolate_Hermite") {
      auto t = number(8), u = t - 1;
      double p = (1 + 2 * t) * u * u, q = t * t * (3 - 2 * t);
      auto m = number(4) * t * u * u, n = number(6) * t * t * u;
      auto b = number(5) * rad, e = number(7) * rad;
      return pair(x * p + z * q + std::cos(b) * m + std::cos(e) * n,
                  y * p + w * q + std::sin(b) * m + std::sin(e) * n);
    }
    std::int64_t mode = a.size() > 3 ? a[3].as_int() : 0;
    if (name.ends_with("_Smooth")) mode = 1;
    if (name.ends_with("_Smoother")) mode = 2;
    if (name.ends_with("_Accelerate")) mode = 3;
    if (name.ends_with("_Decelerate")) mode = 4;
    auto f = ease(z, mode);
    if (name.starts_with("Interpolate_X_Angle"))
      return real(normalized(x + delta_angle(x, y, period) * f, period));
    if (name.ends_with("_PackedInt")) {
      std::uint64_t result{};
      for (unsigned bit{}; bit < 64; bit += 8) {
        double u = double((a[0].as_int() >> bit) & 255), v = double((a[1].as_int() >> bit) & 255);
        result |= (static_cast<std::uint64_t>(real(u + (v - u) * f).as_int()) & 255) << bit;
      }
      return integer(std::bit_cast<std::int64_t>(result));
    }
    auto left = a[0], right = a[1];
    if (name.ends_with("_Array")) {
      if (!left.owns_array() || !left.length_as_array() || !std::isfinite(y)) return bad();
      auto n = left.length_as_array();
      auto pos = std::fmod(normalized(y, n), n);
      auto i = static_cast<unsigned>(pos);
      right = left.index_as_array((i + 1) % n);
      left = left.index_as_array(i);
      f = ease(pos - i, a[2].as_int());
    }
    auto mix = [&](this auto const& self, value const& l, value const& r, unsigned depth) -> value {
      if (!depth) return bad();
      if (!l.owns_array() || !r.owns_array()) return real(l.as_real() + (r.as_real() - l.as_real()) * f);
      if (l.length_as_array() != r.length_as_array()) return bad();
      std::vector<value> out;
      for (unsigned i{}; i < l.length_as_array(); ++i) {
        out.push_back(self(l.index_as_array(i), r.index_as_array(i), depth - 1));
        if (!out.back().has_data()) return {};
      }
      return list(l.get_type()->get_element(), out);
    };
    return mix(left, right, 64);
  }
  if (name.starts_with("GetPoints_")) {
    std::vector<value> points;
    auto count = [&](unsigned i) { return std::max<std::int64_t>(0, a[i].as_int()); };
    bool line = name.ends_with("_Line"), polygon = name.ends_with("_RegularPolygon");
    auto n = count(line ? 4 : 2);
    if (n > bound) return bad();
    if (line) {
      for (std::int64_t i{}; i < n + 2; ++i) {
        double t = double(i) / double(n + 1);
        points.push_back(pair(x + (z - x) * t, y + (w - y) * t));
      }
    } else if (polygon && n) {
      auto skip = count(3), mid = count(4);
      if (mid >= bound || (mid + 1) * n > bound) return bad();
      auto at = [&](std::int64_t i) {
        auto d = number(6) * rad + double(i) * (tau / double(n) * double(skip));
        return std::pair{x + number(5) * std::cos(d), y + number(5) * std::sin(d)};
      };
      for (std::int64_t i{}; i < n; ++i) {
        auto [u, v] = at(i);
        auto [p, q] = at((i + skip % n) % n);
        for (std::int64_t j{}; j <= mid; ++j) {
          auto t = double(j) / double(mid + 1);
          points.push_back(pair(u + (p - u) * t, v + (q - v) * t));
        }
      }
    } else if (n) {
      bool circle = name.ends_with("_Circle");
      double ry = circle ? w : number(4), angle = number(circle ? 4 : 5) * rad;
      double c = std::cos(number(6) * rad), s = std::sin(number(6) * rad);
      auto point = [&](double theta) {
        auto u = w * std::cos(theta), v = ry * std::sin(theta);
        points.push_back(pair(x + u * c - v * s, y + u * s + v * c));
      };
      if (name.ends_with("_EquidistantEllipse")) {
        constexpr double step = 1. / 360;
        auto arc = [&](double d) { return std::hypot(w * std::sin(d), ry * std::cos(d)); };
        constexpr int samples = static_cast<int>(tau / step + .5);
        double length{}, run{};
        for (int i{}; i < samples; ++i) length += arc(angle += step);
        for (int i{}; i < samples && length > 0; ++i) {
          angle += step;
          if (std::floor(double(n) * run / length) >= double(points.size()) && std::cmp_less(points.size(), n)) point(angle);
          run += arc(angle);
        }
        // Degenerate axes or more points than integration steps can undersupply the upstream list.
        while (std::cmp_less(points.size(), n)) point(angle);
      } else {
        for (std::int64_t i{}; i < n; ++i) point(angle + double(i) * (tau / double(n)));
      }
    }
    return list(engine->get_array_type(engine->get_real_type()), points);
  }

  if (name == "psrand") {
    auto seed = static_cast<std::uint64_t>(a.front().as_int());
    private_random_.initialize_state(static_cast<std::uint32_t>(seed ^ (seed >> 32)));
    return {};
  }
  if (name.ends_with("count_rand") || name.ends_with("count_prand")) {
    auto& calls = name.ends_with("_prand") ? private_count_ : random_count_;
    if (name.starts_with("reset_")) {
      calls = 0;
      return {};
    }
    return integer(calls);
  }
  if (name.starts_with("rand") || name.starts_with("prand") || name.ends_with("choose") || name.ends_with("shuffle")) {
    bool effect = name.starts_with('p');
    if (!effect && !check_run_in_main_thread()) return {};
    auto draw = [&](double low, double high) {
      ++(effect ? private_count_ : random_count_);
      return (effect ? private_random_ : *mt_).get_real(low, high);
    };
    if (name.ends_with("choose") || name.ends_with("shuffle")) {
      if (!a[0].owns_array()) return bad();
      auto n = a[0].length_as_array();
      auto pick = [&](unsigned size) {
        return std::min(size - 1, static_cast<unsigned>(draw(0, size - .0000001)));
      };
      if (name.ends_with("choose")) return n ? a[0].index_as_array(pick(n)) : bad();
      std::vector<value> src, out;
      for (unsigned i{}; i < n; ++i) src.push_back(a[0].index_as_array(i));
      while (!src.empty()) {
        auto it = src.begin() + (src.size() == 1 ? 0u : pick(static_cast<unsigned>(src.size())));
        out.push_back(*it);
        src.erase(it);
      }
      return list(a.front().get_type()->get_element(), out);
    }
    bool array = name.ends_with("_array"), integral = name.contains("_int");
    auto n = array ? a.front().as_int() : 1;
    if (n < 0 || n > bound) return bad();
    auto random = [&] {
      auto low = integral ? double(a[array].as_int()) : a[array].as_real();
      auto high = integral ? double(a[array + 1].as_int()) + .9999999 : a[array + 1].as_real();
      auto result = real(draw(low, high));
      return integral ? integer(result.as_int()) : result;
    };
    if (!array) return random();
    std::vector<value> result;
    while (n--) result.push_back(random());
    return list(integral ? engine->get_int_type() : engine->get_real_type(), result);
  }
  if (name == "GetCommonData") return Func_GetCommonData(vm, a[0], {});
  if (name == "GetAreaCommonData") return api_get_area_common_data(vm, a[0], a[1], {});
  auto& manager = *common_data_manager_;
  if (name == "DeleteWholeAreaCommonData") {
    manager.erase(area_key(a[0].utf8()));
    return {};
  }
  if (name == "LoadCommonDataValuePointer" || name == "LoadAreaCommonDataValuePointer") {
    unsigned offset = name.starts_with("LoadArea") ? 1 : 0;
    auto area = offset ? area_key(a[0].utf8()) : manager.get_default_area_name();
    return integer(manager.load_handle(area, area_key(a[offset].utf8()),
                                       a.size() > offset + 1 ? &a.back() : nullptr));
  }
  if (name == "IsValidCommonDataValuePointer")
    return boolean(manager.access_handle(a[0].as_int(), nullptr, nullptr));
  if (name == "SetCommonDataPtr") {
    manager.access_handle(a[0].as_int(), nullptr, &a[1]);
    return {};
  }
  if (name == "GetCommonDataPtr") {
    auto result = a.size() == 2 ? a[1] : value{};
    manager.access_handle(a[0].as_int(), &result, nullptr);
    return result;
  }
  if (name.ends_with("CommonDataAreaA2"))
    return boolean(common_file(a[0].utf8(), a[1].utf8(), name.starts_with("Save")));
  if (name == "WriteLog" || name == "RaiseMessageWindow") {
    std::string msg;
    for (auto const& v : a) {
      if (&v != a.data()) msg += ',';
      msg += v.utf8();
    }
    Func_WriteLog(script::to_script_text(msg));
    return name == "WriteLog" ? value{} : integer(1);
  }
  if (name.starts_with("GetSystemTime")) {
    using namespace std::chrono;
    auto duration = system_clock::now().time_since_epoch();
    if (name.ends_with("MilliS")) return integer(duration_cast<milliseconds>(duration).count());
    if (name.ends_with("MicroS")) return integer(duration_cast<microseconds>(duration).count());
    return integer(duration_cast<nanoseconds>(duration).count());
  }
  if (name == "GetModuleName") return string(PathProperty::module_name());
  if (name == "GetWorkingDirectory") {
    std::error_code ec;
    auto path = std::filesystem::current_path(ec);
    return ec ? bad() : string(io::utf8_path(path.native()));
  }
  if (name == "GetParentScriptDirectory")
    return string(services_.parent_directory.empty() ? PathProperty::get_file_directory(io::utf8_path(engine_->get_path()))
                                                      : services_.parent_directory);
  if (name == "GetCurrentScriptPath")
    return string(io::utf8_path(engine_->lines ? engine_->lines->lookup(vm.get_current_line()).path_ : engine_->get_path()));
  if (name.starts_with("GetFile") || name.ends_with("Exists")) {
    auto path = a[0].utf8();
    if (name == "GetFileName") return string(PathProperty::get_file_name(path));
    if (name == "GetFileNameWithoutExtension") return string(PathProperty::get_file_name_without_extension(path));
    if (name == "GetFileTopDirectory") return string(PathProperty::get_directory_name(path));
    if (name == "GetFileExtension") return string(PathProperty::get_file_extension(path));
    if (name == "GetFileDirectoryFromModule")
      return string(PathProperty::reduce_module_directory(PathProperty::get_file_directory(path)));
    if (path.empty() || path.contains('\0')) return boolean(false);
    std::error_code ec;
    if (name == "IsDirectoryExists")
      return boolean(std::filesystem::is_directory(io::native_path(path), ec) ||
                     (services_.archive_directory && services_.archive_directory(path)));
    return boolean(std::filesystem::is_regular_file(io::native_path(path), ec) ||
                   (services_.files && services_.files->resolve(path)));
  }
  if (name == "DigitToArray" || name == "CountDigits") {
    auto input = a[0].as_int();
    auto magnitude = input < 0 ? 0ULL - static_cast<std::uint64_t>(input) : static_cast<std::uint64_t>(input);
    if (name == "CountDigits") return integer(std::to_string(magnitude).size());
    auto width = a.size() == 2 ? a[1].as_int() : 0;
    if (width < 0 || width > bound) return bad();
    std::vector<value> digits;
    while (a.size() == 1 ? magnitude != 0 : std::cmp_less(digits.size(), width)) {
      digits.push_back(integer(magnitude % 10));
      magnitude /= 10;
    }
    std::ranges::reverse(digits);
    return list(engine->get_int_type(), digits);
  }
  if (name == "IntToString" || name == "itoa") return string(std::to_string(a[0].as_int()));
  if (name == "atoi") {
    auto radix = a.size() == 2 ? a[1].as_int() : 10;
    if (radix != 0 && (radix < 2 || radix > 36)) return bad();
    auto input = a[0].utf8();
    std::string_view digits{input};
    while (!digits.empty() && ascii::space(digits.front())) digits.remove_prefix(1);
    bool negative = digits.starts_with('-');
    if (negative || digits.starts_with('+')) digits.remove_prefix(1);
    if ((radix == 0 || radix == 16) && (digits.starts_with("0x") || digits.starts_with("0X"))) {
      radix = 16;
      digits.remove_prefix(2);
    } else if (!radix) radix = digits.starts_with('0') ? 8 : 10;
    // Native atoi accepts a numeric prefix and saturates on signed overflow.
    std::uint64_t magnitude{};
    auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), magnitude, static_cast<int>(radix));
    constexpr auto limit = std::numeric_limits<std::int64_t>::max();
    if (parsed.ec == std::errc::result_out_of_range || magnitude > static_cast<std::uint64_t>(limit))
      return integer(negative ? -limit - 1 : limit);
    auto n = static_cast<std::int64_t>(magnitude);
    return integer(negative ? -n : n);
  }
  if (name.starts_with("Is") || name == "ToLower" || name == "ToUpper") {
    bool array = a[0].owns_array();
    auto input = array ? codepoints(a[0]) : std::u32string(1, a[0].as_char());
    if (name.starts_with("Is")) return boolean(std::ranges::all_of(input, [&](char32_t ch) -> bool {
      if (name == "IsAlnum") return ascii::alnum(ch);
      if (name == "IsAlpha") return ascii::alpha(ch);
      if (name == "IsUpper") return ascii::upper(ch);
      if (name == "IsLower") return ascii::lower(ch);
      return ch < 128;
    }));
    for (auto& ch : input) ch = name == "ToUpper" ? ascii::to_upper(ch) : ascii::to_lower(ch);
    return array ? point_string(*engine, input) : value{engine->get_char_type(), input.front()};
  }
  if (name == "SplitString2") {
    auto input = a[0].utf8(), delimiter = a[1].utf8();
    if (delimiter.empty()) return bad();
    std::vector<value> fields;
    std::size_t start{};
    for (;;) {
      auto end = input.find(delimiter, start);
      fields.push_back(string(input.substr(start, end - start)));
      if (end == input.npos) break;
      start = end + delimiter.size();
    }
    return list(engine->get_string_type(), fields);
  }
  if (name.starts_with("Regex")) {
    auto input = codepoints(a[0]), pattern = codepoints(a[1]);
    auto replacement = name == "RegexReplace" ? codepoints(a[2]) : std::u32string{};
    Pattern regex{pattern, input};
    std::vector<value> result;
    std::u32string output;
    std::size_t head{}, start{}, captured{};
    auto consume = [&](std::size_t begin, std::size_t end, auto const& groups) {
      if (name == "RegexReplace") {
        output.append(input, head, begin - head);
        for (std::size_t i{}; i < replacement.size() && output.size() < bound; ++i) {
          if (replacement[i] != '$' || i + 1 == replacement.size()) { output += replacement[i]; continue; }
          auto ch = replacement[++i];
          if (ch == '$') output += '$';
          else if (ch == '&') output += groups[0];
          else if (ch == 96) output.append(input, head, begin - head);
          else if (ch == 39) output.append(input, end);
          else if (ch >= '0' && ch <= '9') {
            unsigned index = ch - '0';
            if (i + 1 < replacement.size() && ascii::digit(replacement[i + 1]))
              index = index * 10 + replacement[++i] - '0';
            if (index < groups.size()) output += groups[index];
          } else { output += '$'; output += ch; }
        }
      } else {
        std::vector<value> row;
        for (auto part : groups) {
          captured += 1 + part.size();
          if (captured > bound) return;
          row.push_back(point_string(*engine, part));
        }
        if (name == "RegexMatch") result = std::move(row);
        else result.push_back(list(engine->get_string_type(), row));
      }
      head = end;
      start = end + (begin == end);
    };
    while (regex.search(start, consume)) {
      if (captured > bound) return bad();
      if (name == "RegexMatch") break;
      if (output.size() >= bound || result.size() >= bound) return bad();
    }
    if (!regex.valid()) return bad();
    if (name == "RegexReplace") return point_string(*engine, output.append(input, head));
    return list(name == "RegexMatchRepeated" ? engine->get_array_type(engine->get_string_type()) :
                                              engine->get_string_type(), result);
  }
  if (name == "StringFormat") {
    // Interpret the upstream type string without manufacturing a platform va_list.
    auto format = codepoints(a[0]);
    auto types = a[1].utf8();
    if (types.size() != a.size() - 2) return string("[invalid argc]");
    std::u32string out;
    std::size_t arg{};
    auto invalid = [&] { return string("[invalid format]"); };
    for (std::size_t i{}; i < format.size(); ++i) {
      if (format[i] != '%') { out += format[i]; continue; }
      if (++i == format.size()) return invalid();
      if (format[i] == '%') { out += '%'; continue; }
      if (arg >= types.size()) return string("[invalid argc]");
      auto flags = i;
      while (i < format.size() && std::u32string_view{U"+-0# "}.contains(format[i])) ++i;
      auto options = std::u32string_view{format}.substr(flags, i - flags);
      auto number_field = [&] {
        int n{};
        while (i < format.size() && format[i] >= '0' && format[i] <= '9') {
          n = n * 10 + format[i++] - '0';
          if (n > 4096) break;
        }
        return n;
      };
      auto width = number_field();
      int precision = -1;
      if (i < format.size() && format[i] == '.') {
        ++i;
        precision = number_field();
      }
      if (width > 4096 || precision > 4096) return invalid();
      while (i < format.size() && std::u32string_view{U"hlI64"}.contains(format[i])) ++i;
      if (i == format.size()) return invalid();
      auto code = format[i];
      auto const& item = a[2 + arg];
      auto kind = types[arg++];
      std::u32string prefix, part;
      auto sign = [&](bool negative) {
        if (negative) prefix = U"-";
        else if (options.contains('+')) prefix = U"+";
        else if (options.contains(' ')) prefix = U" ";
      };
      bool numeric = false;
      if (kind == 's' && code == 's') {
        part = codepoints(item);
        if (precision >= 0 && std::cmp_less(precision, part.size())) part.resize(precision);
      } else if (kind == 'f' && std::u32string_view{U"fFeEgG"}.contains(code)) {
        double v = item.as_real();
        numeric = true;
        sign(std::signbit(v));
        if (precision < 0) precision = 6;
        auto style = code == 'e' || code == 'E' ? std::chars_format::scientific :
                     code == 'g' || code == 'G' ? std::chars_format::general : std::chars_format::fixed;
        std::array<char, 4608> text{};
        auto [last, ec] = std::to_chars(text.data(), text.data() + text.size(), std::abs(v), style, precision);
        if (ec != std::errc{}) return invalid();
        part.assign(text.data(), last);
        if (ascii::upper(code)) for (auto& ch : part) ch = ascii::to_upper(ch);
        if (options.contains('#') && precision == 0 && style == std::chars_format::fixed) part += '.';
      } else if (kind == 'd' || kind == 'l') {
        auto v = item.as_int();
        if (kind == 'd') v = static_cast<std::int32_t>(v);
        if (code == 'c') part += static_cast<char32_t>(v);
        else {
          if (!std::u32string_view{U"diuoxX"}.contains(code)) return invalid();
          bool decimal = code == 'i' || code == 'd';
          numeric = precision < 0;
          if (decimal) sign(v < 0);
          auto magnitude = static_cast<std::uint64_t>(v);
          if (decimal && v < 0) magnitude = 0 - magnitude;
          if (!decimal && kind == 'd') magnitude = static_cast<std::uint32_t>(magnitude);
          int base = code == 'o' ? 8 : code == 'x' || code == 'X' ? 16 : 10;
          std::array<char, 32> text{};
          auto result = std::to_chars(text.data(), text.data() + text.size(), magnitude, base);
          if (precision || magnitude) part.assign(text.data(), result.ptr);
          if (code == 'X') for (auto& ch : part) ch = ascii::to_upper(ch);
          if (std::cmp_greater(precision, part.size())) part.insert(0, precision - part.size(), '0');
          if (options.contains('#') && base == 16 && magnitude) prefix = code == 'x' ? U"0x" : U"0X";
          if (options.contains('#') && base == 8 && !part.starts_with('0')) prefix = U"0";
        }
      } else return invalid();
      auto size = prefix.size() + part.size();
      if (std::cmp_greater(width, size)) {
        if (options.contains('-')) part.append(width - size, ' ');
        else if (numeric && options.contains('0')) part.insert(0, width - size, '0');
        else out.append(width - size, ' ');
      }
      out += prefix;
      out += part;
      if (out.size() > bound) return bad();
    }
    return point_string(*engine, out);
  }
  return bad();
}
}  // namespace engine::runtime
