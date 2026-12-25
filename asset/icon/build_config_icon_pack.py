"""Build Windows multi-resolution icon (.ico) and 1024px master assets for dnc_config (R3 I-beam wrench).

Design spec (confirmed target: R3 凹槽修长机械扳手 + P2 温润暖中性灰哑光塑料):
  - Base: production dnc.exe brushed-metal Yin-Yang (plate +42 deg, orthogonal eyes +132 deg,
          rho=2.0 transparent cusp notches, arc-tangent grazing exclusion, sqrt(n) optical scaling)
          placed at (256, 256), R=256, r=128 inside viewBox="0 0 512 512"
  - Hexagonal eyes (cornerFrac=0.12): upper white rotated 135 deg (+15 deg mod 60 deg) flush with
    the 45 deg wrench jaw; lower black upright (0 deg)
  - Wrench: R3 forged arc-head I-beam wrench, 45 deg BL->TR (rotate 135 deg), mirror-symmetric,
            flat chamfered butt, zero stroke, zero metallic streaks, zero cutout gap
  - P2 matte plastic: #8C8B87 -> #807F7B -> #71706C; recessed groove #6D6C68 -> #767571 -> #7D7C78
    (groove & soft contact shadow dy=1.8, blur=2.8, opacity=0.24 enabled ONLY at >=48px)

Windows icons and SVG masters under app/, previews in workspace/
  - dnc_config.ico : 10 dedicated optical frames (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
  - dnc_config.svg : 1024x1024 upper-limit master SVG (124 main lines/half, 28 eye lines/eye)
  - dnc_config.png : 1024x1024 RGBA transparent PNG rendered from dnc_config.svg with soft shadow
"""

from __future__ import annotations

from io import BytesIO
import math
import pathlib
import random
import struct
import xml.etree.ElementTree as ET

import cairosvg
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT_DIR = pathlib.Path(__file__).resolve().parents[2] / "app"
ARTIFACT_DIR = pathlib.Path(__file__).resolve().parent / "workspace"
MAIN_ICO_PATH = OUT_DIR / "dnc.ico"
ICO_PATH = OUT_DIR / "dnc_config.ico"
CEIL_SVG_PATH = OUT_DIR / "dnc_config.svg"
CEIL_PNG_PATH = ARTIFACT_DIR / "dnc_config.png"
VERIFY_PNG = ARTIFACT_DIR / "dnc_config_pack_verify.png"

ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
CEIL_SIZE = 1024

GRAIN_ANGLE = 42.0
WRENCH_DEG = 135.0
PLASTIC_STOPS = ("#8C8B87", "#807F7B", "#71706C")
GROOVE_STOPS = ("#6D6C68", "#767571", "#7D7C78")
BASE_CX, BASE_CY, BASE_R, BASE_EYE_R = 256.0, 256.0, 256.0, 37.0 * 256.0 / 204.0


def fmt(v: float) -> str:
    s = f"{v:.2f}".rstrip("0").rstrip(".")
    return "0" if s == "-0" else s


def pt(x: float, y: float) -> str:
    return f"{fmt(x)},{fmt(y)}"


def rounded_polygon_d(verts: list[tuple[tuple[float, float], float]]) -> str:
    n = len(verts)
    parts: list[str] = []
    for i in range(n):
        prev_p = verts[(i - 1) % n][0]
        cur_p, radius = verts[i]
        next_p = verts[(i + 1) % n][0]
        v1x, v1y = prev_p[0] - cur_p[0], prev_p[1] - cur_p[1]
        v2x, v2y = next_p[0] - cur_p[0], next_p[1] - cur_p[1]
        l1 = math.hypot(v1x, v1y)
        l2 = math.hypot(v2x, v2y)
        d = min(radius, l1 * 0.44, l2 * 0.44)
        p1 = (cur_p[0] + v1x * (d / l1), cur_p[1] + v1y * (d / l1))
        p2 = (cur_p[0] + v2x * (d / l2), cur_p[1] + v2y * (d / l2))
        parts.append(("M " if i == 0 else "L ") + pt(*p1))
        parts.append(f"Q {pt(*cur_p)} {pt(*p2)}")
    return " ".join(parts) + " Z"


def hex_path(cx: float, cy: float, radius: float, corner_frac: float = 0.12) -> str:
    pts = [
        (cx + radius * math.cos(math.radians(i * 60)), cy + radius * math.sin(math.radians(i * 60)))
        for i in range(6)
    ]
    parts: list[str] = []
    for i in range(6):
        prev_p, cur_p, next_p = pts[(i + 5) % 6], pts[i], pts[(i + 1) % 6]
        p1 = (
            cur_p[0] + (prev_p[0] - cur_p[0]) * corner_frac,
            cur_p[1] + (prev_p[1] - cur_p[1]) * corner_frac,
        )
        p2 = (
            cur_p[0] + (next_p[0] - cur_p[0]) * corner_frac,
            cur_p[1] + (next_p[1] - cur_p[1]) * corner_frac,
        )
        parts.append(("M " if i == 0 else "L ") + pt(*p1))
        parts.append(f"Q {pt(*cur_p)} {pt(*p2)}")
    return " ".join(parts) + " Z"


def rounded_rect_path(x0: float, y0: float, x1: float, y1: float, r: float) -> str:
    return rounded_polygon_d([((x0, y0), r), ((x1, y0), r), ((x1, y1), r), ((x0, y1), r)])


def taiji_paths(cx: float, cy: float, R: float, rho: float = 2.0) -> tuple[str, str, str, dict[str, tuple[float, float]]]:
    r = R / 2.0
    yf = -(R - 3.0 * rho)
    xf = -math.sqrt(4.0 * rho * (R - 2.0 * rho))

    p_out = (cx + xf * R / (R - rho), cy + yf * R / (R - rho))
    p_in = (cx + xf * r / (r + rho), (cy - r) + (yf + r) * r / (r + rho))
    q_out = (cx - xf * R / (R - rho), cy - yf * R / (R - rho))
    q_in = (cx - xf * r / (r + rho), (cy + r) - (yf + r) * r / (r + rho))

    s_shared_d = (
        f"M {pt(*p_in)} A {fmt(r)},{fmt(r)} 0 0,0 {pt(cx, cy)} "
        f"A {fmt(r)},{fmt(r)} 0 0,1 {pt(*q_in)}"
    )
    white_d = (
        f"M {pt(*p_out)} A {fmt(rho)},{fmt(rho)} 0 0,1 {pt(*p_in)} "
        f"A {fmt(r)},{fmt(r)} 0 0,0 {pt(cx, cy)} "
        f"A {fmt(r)},{fmt(r)} 0 0,1 {pt(cx + r, cy + r)} "
        f"A {fmt(r)},{fmt(r)} 0 0,1 {pt(cx, cy + R)} "
        f"A {fmt(R)},{fmt(R)} 0 0,1 {pt(cx - R, cy)} "
        f"A {fmt(R)},{fmt(R)} 0 0,1 {pt(*p_out)} Z"
    )
    black_d = (
        f"M {pt(*q_out)} A {fmt(rho)},{fmt(rho)} 0 0,1 {pt(*q_in)} "
        f"A {fmt(r)},{fmt(r)} 0 0,0 {pt(cx, cy)} "
        f"A {fmt(r)},{fmt(r)} 0 0,1 {pt(cx - r, cy - r)} "
        f"A {fmt(r)},{fmt(r)} 0 0,1 {pt(cx, cy - R)} "
        f"A {fmt(R)},{fmt(R)} 0 0,1 {pt(cx + R, cy)} "
        f"A {fmt(R)},{fmt(R)} 0 0,1 {pt(*q_out)} Z"
    )
    return white_d, black_d, s_shared_d, {"p_out": p_out, "q_out": q_out}


def subtract_intervals(
    base: tuple[float, float], forbidden: list[tuple[float, float]], min_gap: float = 6.0
) -> list[tuple[float, float]]:
    lo, hi = base
    merged: list[tuple[float, float]] = []
    for a, b in sorted(forbidden):
        if b <= lo or a >= hi:
            continue
        a_c, b_c = max(lo, a), min(hi, b)
        if merged and a_c <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], b_c))
        else:
            merged.append((a_c, b_c))
    out: list[tuple[float, float]] = []
    cur = lo
    for a, b in merged:
        if a - cur >= min_gap:
            out.append((cur, a))
        cur = max(cur, b)
    if hi - cur >= min_gap:
        out.append((cur, hi))
    return out


def sample_from_intervals(intervals: list[tuple[float, float]], u: float) -> float:
    total = sum(b - a for a, b in intervals)
    target = max(0.0, min(1.0, u)) * total
    acc = 0.0
    for a, b in intervals:
        seg = b - a
        if target <= acc + seg:
            return a + (target - acc)
        acc += seg
    return intervals[-1][1]


def main_valid_v_intervals(
    R: float, eye_r: float, tone: str, target_px: int, extra_pad: float = 0.0
) -> list[tuple[float, float]]:
    s = R / 256.0
    r = R / 2.0
    cos_a = math.cos(math.radians(GRAIN_ANGLE))
    v_u, v_l = -r * cos_a, +r * cos_a
    s_t1, s_t2 = v_u + r, v_l - r

    if target_px <= 48:
        outer_pad, s_pad, e_pad = 28.0 * s, 13.0 * s, 10.0 * s
    elif target_px <= 128:
        outer_pad, s_pad, e_pad = 24.0 * s, 11.0 * s, 8.5 * s
    elif target_px <= 512:
        outer_pad, s_pad, e_pad = 20.0 * s, 9.5 * s, 7.5 * s
    else:
        outer_pad, s_pad, e_pad = 18.0 * s, 8.5 * s, 6.8 * s

    base = (-R + outer_pad + extra_pad, R - outer_pad - extra_pad)
    forbidden = [
        (s_t1 - s_pad - extra_pad, s_t1 + s_pad + extra_pad),
        (s_t2 - s_pad - extra_pad, s_t2 + s_pad + extra_pad),
    ]
    ev = v_l if tone == "white" else v_u
    forbidden.append((ev - eye_r - e_pad - extra_pad, ev - eye_r + e_pad + extra_pad))
    forbidden.append((ev + eye_r - e_pad - extra_pad, ev + eye_r + e_pad + extra_pad))
    return subtract_intervals(base, forbidden, min_gap=6.0 * s)


def tier_params(target_px: int) -> dict[str, object]:
    table: dict[int, tuple[tuple[int, int, int], tuple[int, int, int]]] = {
        16:   ((11, 5, 0),  (4, 0, 0)),
        20:   ((12, 5, 0),  (4, 0, 0)),
        24:   ((14, 5, 0),  (4, 0, 0)),
        32:   ((16, 6, 0),  (5, 0, 0)),
        40:   ((18, 7, 0),  (6, 0, 0)),
        48:   ((20, 7, 0),  (6, 0, 0)),
        64:   ((22, 7, 1),  (7, 0, 0)),
        96:   ((26, 8, 2),  (9, 0, 0)),
        128:  ((30, 10, 2), (10, 0, 0)),
        256:  ((40, 14, 4), (12, 2, 0)),
        512:  ((56, 20, 6), (16, 4, 0)),
        1024: ((78, 28, 9), (22, 6, 0)),
    }
    main_cnt, eye_cnt, = table[target_px]
    is_small = target_px <= 48
    return {
        "main_cnt": main_cnt,
        "eye_cnt": eye_cnt,
        "is_small": is_small,
        "density_scale": math.sqrt(target_px / 32.0),
    }


def build_streaks(
    *,
    cx: float,
    cy: float,
    R: float,
    eye_r: float,
    span_u: float,
    span_v: float,
    angle_deg: float,
    seed: int,
    counts: tuple[int, int, int],
    tone: str,
    target_px: int,
    is_main: bool,
    is_small: bool,
) -> tuple[str, int]:
    n_cont, n_seg, n_pair = counts
    rng = random.Random(seed)
    rad = math.radians(angle_deg)
    ux, uy = math.cos(rad), math.sin(rad)
    vx, vy = -uy, ux

    unit_s = R / 256.0
    sw_scale = min(2.65, (512.0 / target_px) ** 0.30) * unit_s
    op_mult = 0.92 if (48 < target_px <= 128) else 1.0
    jitter_lo, jitter_hi = (0.30, 0.70) if target_px <= 128 else (0.22, 0.78)
    min_seg_len = (14.0 * unit_s) if not is_main else max(16.0 * unit_s, 16.0 * sw_scale)

    if is_main:
        v_iv = main_valid_v_intervals(R, eye_r, tone, target_px, 0.0)
        v_iv_p = main_valid_v_intervals(R, eye_r, tone, target_px, 2.5 * sw_scale)
    else:
        v_iv = [(-span_v, span_v)]
        v_iv_p = v_iv

    buckets: dict[tuple[str, float, float], list[str]] = {}
    line_count = 0

    def add_seg(v_off: float, u0: float, u1: float, color: str, sw: float, op: float) -> None:
        nonlocal line_count
        sw_q = round(sw * 20) / 20.0
        op_q = round((op * op_mult) * 50) / 50.0
        if op_q < 0.02:
            return
        x0 = cx + u0 * ux + v_off * vx
        y0 = cy + u0 * uy + v_off * vy
        x1 = cx + u1 * ux + v_off * vx
        y1 = cy + u1 * uy + v_off * vy
        buckets.setdefault((color, sw_q, op_q), []).append(f"M {pt(x0, y0)} L {pt(x1, y1)}")
        line_count += 1

    for i in range(n_cont):
        base_v = sample_from_intervals(v_iv, (i + rng.uniform(jitter_lo, jitter_hi)) / max(n_cont, 1))
        if is_small:
            if is_main:
                sw = rng.uniform(0.95, 1.48) * sw_scale
                hi = (i % 2 == 0) if tone == "white" else (i % 3 != 1)
                if tone == "white":
                    add_seg(base_v, -span_u, span_u, "#FFFFFF" if hi else "#000000", sw, rng.uniform(0.26, 0.42) if hi else rng.uniform(0.03, 0.05))
                else:
                    add_seg(base_v, -span_u, span_u, "#FFFFFF" if hi else "#000000", sw, rng.uniform(0.09, 0.16) if hi else rng.uniform(0.04, 0.08))
            else:
                sw = rng.uniform(0.94, 1.39) * sw_scale
                hi = (i % 2 == 0)
                if tone == "white":
                    add_seg(base_v, -span_u, span_u, "#FFFFFF" if hi else "#000000", sw, rng.uniform(0.36, 0.50) if hi else rng.uniform(0.04, 0.06))
                else:
                    add_seg(base_v, -span_u, span_u, "#FFFFFF" if hi else "#000000", sw, rng.uniform(0.12, 0.18) if hi else rng.uniform(0.05, 0.08))
        else:
            sw = (rng.uniform(2.00, 2.35) if (is_main and rng.random() < 0.15) else rng.uniform(1.10, 1.90 if is_main else 1.50)) * sw_scale
            hi = rng.random() < (0.56 if tone == "white" else 0.62)
            if tone == "white":
                add_seg(base_v, -span_u, span_u, "#FFFFFF" if hi else "#000000", sw, rng.uniform(0.30, 0.55) if hi else rng.uniform(0.05, 0.11))
            else:
                add_seg(base_v, -span_u, span_u, "#FFFFFF" if hi else "#000000", sw, rng.uniform(0.10, 0.21) if hi else rng.uniform(0.07, 0.15))

    placed, attempts = 0, 0
    while placed < n_seg and attempts < n_seg * 12:
        attempts += 1
        v_off = sample_from_intervals(v_iv, (placed + rng.uniform(0.18, 0.82)) / max(n_seg, 1))
        u_c = rng.gauss(-0.44 * span_u, 0.26 * span_u) if rng.random() < 0.68 else rng.uniform(-0.80 * span_u, 0.80 * span_u)
        hl = rng.uniform(0.24 * span_u, 0.56 * span_u)
        u0, u1 = max(-span_u, u_c - hl), min(span_u, u_c + hl)
        if u1 - u0 < min_seg_len:
            continue
        npk = math.exp(-((u_c / span_u + 0.44) / 0.34) ** 2)
        if is_small:
            sw = rng.uniform(2.40, 3.05) * sw_scale
            op = min(0.58, rng.uniform(0.36, 0.48) + 0.10 * npk) if tone == "white" else min(0.28, rng.uniform(0.16, 0.22) + 0.06 * npk)
            add_seg(v_off, u0, u1, "#FFFFFF", sw, op)
        else:
            sw = (rng.uniform(1.90, 2.30) if (is_main and rng.random() < 0.18) else rng.uniform(1.10 if is_main else 0.95, 1.85 if is_main else 1.48)) * sw_scale
            hi = rng.random() < (0.64 if tone == "white" else 0.72)
            if tone == "white":
                add_seg(v_off, u0, u1, "#FFFFFF" if hi else "#000000", sw, min(0.68, rng.uniform(0.32, 0.52) + 0.14 * npk) if hi else rng.uniform(0.05, 0.11))
            else:
                add_seg(v_off, u0, u1, "#FFFFFF" if hi else "#000000", sw, min(0.30, rng.uniform(0.11, 0.21) + 0.09 * npk) if hi else rng.uniform(0.07, 0.14))
        placed += 1

    for p_idx in range(n_pair):
        v_off = sample_from_intervals(v_iv_p, (p_idx + rng.uniform(0.22, 0.78)) / max(n_pair, 1))
        sw = (rng.uniform(1.05, 1.50) if is_main else rng.uniform(0.85, 1.18)) * sw_scale
        if tone == "white":
            add_seg(v_off - sw * 0.85, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.36, 0.50))
            add_seg(v_off + sw * 0.85, -span_u, span_u, "#000000", sw, rng.uniform(0.06, 0.11))
        else:
            add_seg(v_off - sw * 0.85, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.14, 0.23))
            add_seg(v_off + sw * 0.85, -span_u, span_u, "#000000", sw, rng.uniform(0.09, 0.16))

    elems: list[str] = []
    for (color, sw, op), segs in sorted(buckets.items(), key=lambda kv: (kv[0][0] == "#FFFFFF", kv[0][2])):
        elems.append(
            f'<path d="{" ".join(segs)}" fill="none" stroke="{color}" stroke-opacity="{op:.2f}" '
            f'stroke-width="{sw:.2f}" stroke-linecap="butt"/>'
        )
    return "\n      ".join(elems), line_count


def build_r3_ibeam_paths(eye_r: float, clearance: float, is_small_px: bool) -> tuple[str, str]:
    """Exact R3 forged arc-head I-beam open-end wrench with C1-tangent concave neck & flat chamfered butt."""
    jaw_front_x = 20.5
    head_cx = 14.0
    head_r = 71.0 if is_small_px else 68.0
    neck_join_angle_deg = 44.0
    neck_x = 118.0
    hw = 25.0 if is_small_px else 22.0
    r_butt = 5.0
    # Exact 8-bit 2D Gaussian corner shadow reach (stdDeviation=2.8, opacity=0.24) is 5.0 SVG units:
    # places the unclipped shadow flush against x=0 with zero X<0 overflow and zero wasted left gap.
    shadow_margin = 5.0
    butt_x = (BASE_CX - shadow_margin) * math.sqrt(2.0) - hw + 0.5 * r_butt

    a = eye_r * math.sqrt(3.0) / 2.0
    jaw_half = a + clearance
    seat_back_x = eye_r * 0.50
    seat_tip_x = eye_r + clearance

    dx_front = -jaw_front_x - head_cx
    dy_front = math.sqrt(max(0.0, head_r * head_r - dx_front * dx_front))
    nose_r = 4.6
    mouth_join_y = jaw_half + 4.2
    assert dy_front > mouth_join_y + 2.0

    ang = math.radians(neck_join_angle_deg)
    hx_back = head_cx + head_r * math.cos(ang)
    hy_back = head_r * math.sin(ang)
    tx, ty = math.sin(ang), -math.cos(ang)
    t_len1 = (neck_x - hx_back) * 0.42 / max(tx, 0.35)
    c1 = (hx_back + tx * t_len1, hy_back + ty * t_len1)
    t_len2 = (neck_x - hx_back) * 0.42
    c2 = (neck_x - t_len2, hw)

    r_in, r_seat = 3.2, 3.0
    ux_tip_in = -jaw_front_x + 3.0
    tip_arc_x = -jaw_front_x + 4.2
    tip_arc_y = math.sqrt(max(0.0, head_r * head_r - (tip_arc_x - head_cx) ** 2))

    body_d = " ".join([
        f"M {pt(ux_tip_in, -jaw_half)}",
        f"L {pt(seat_back_x - r_in, -jaw_half)}",
        f"Q {pt(seat_back_x, -jaw_half)} {pt(seat_back_x + r_in * 0.55, -jaw_half + r_in * 0.8)}",
        f"L {pt(seat_tip_x - r_seat * 0.52, -r_seat * 0.88)}",
        f"Q {pt(seat_tip_x, 0.0)} {pt(seat_tip_x - r_seat * 0.52, r_seat * 0.88)}",
        f"L {pt(seat_back_x + r_in * 0.55, jaw_half - r_in * 0.8)}",
        f"Q {pt(seat_back_x, jaw_half)} {pt(seat_back_x - r_in, jaw_half)}",
        f"L {pt(ux_tip_in, jaw_half)}",
        f"Q {pt(-jaw_front_x, jaw_half)} {pt(-jaw_front_x, mouth_join_y)}",
        f"L {pt(-jaw_front_x, max(mouth_join_y, dy_front - nose_r * 1.4))}",
        f"Q {pt(-jaw_front_x, dy_front)} {pt(tip_arc_x, tip_arc_y)}",
        f"A {fmt(head_r)},{fmt(head_r)} 0 0,0 {pt(hx_back, hy_back)}",
        f"C {pt(*c1)} {pt(*c2)} {pt(neck_x, hw)}",
        f"L {pt(butt_x - r_butt, hw)}",
        f"Q {pt(butt_x, hw)} {pt(butt_x, hw - r_butt)}",
        f"L {pt(butt_x, -hw + r_butt)}",
        f"Q {pt(butt_x, -hw)} {pt(butt_x - r_butt, -hw)}",
        f"L {pt(neck_x, -hw)}",
        f"C {pt(c2[0], -c2[1])} {pt(c1[0], -c1[1])} {pt(hx_back, -hy_back)}",
        f"A {fmt(head_r)},{fmt(head_r)} 0 0,0 {pt(tip_arc_x, -tip_arc_y)}",
        f"Q {pt(-jaw_front_x, -dy_front)} {pt(-jaw_front_x, -max(mouth_join_y, dy_front - nose_r * 1.4))}",
        f"L {pt(-jaw_front_x, -mouth_join_y)}",
        f"Q {pt(-jaw_front_x, -jaw_half)} {pt(ux_tip_in, -jaw_half)}",
        "Z",
    ])
    groove_d = rounded_rect_path(126.0, -8.2, butt_x - 22.0, 8.2, 3.6)
    return body_d, groove_d


def build_svg_for_size(
    target_px: int,
    *,
    include_shadow_filter: bool = True,
    layer: str = "all",  # "all" | "base" | "wrench"
) -> tuple[str, dict[str, int]]:
    cx, cy, R, eye_r = BASE_CX, BASE_CY, BASE_R, BASE_EYE_R
    r = R / 2.0
    eye_wx, eye_wy = cx, cy - r
    eye_bx, eye_by = cx, cy + r

    tp = tier_params(target_px)
    main_cnt = tp["main_cnt"]
    eye_cnt = tp["eye_cnt"]
    is_small_tier = bool(tp["is_small"])
    density_scale = float(tp["density_scale"])
    is_small_px = target_px <= 24

    if target_px <= 24:
        pw_stops = [("0%", "#D4DAE4"), ("36%", "#F6F8FB"), ("72%", "#C2C9D4"), ("100%", "#D8DEE7")]
        pb_stops = [("0%", "#2B303A"), ("34%", "#48505E"), ("64%", "#0C0E12"), ("100%", "#383F4B")]
    elif target_px <= 48:
        pw_stops = [("0%", "#D2D8E2"), ("36%", "#F5F7FA"), ("72%", "#C0C7D2"), ("100%", "#D6DCE5")]
        pb_stops = [("0%", "#2B303A"), ("34%", "#464E5B"), ("64%", "#0E1014"), ("100%", "#363C47")]
    else:
        pw_stops = [("0%", "#CFD5DF"), ("36%", "#F3F5F8"), ("72%", "#BCC3CE"), ("100%", "#D4DAE3")]
        pb_stops = [("0%", "#2A2F38"), ("34%", "#444B57"), ("64%", "#0F1115"), ("100%", "#343A45")]
    ew_stops = [("0%", "#D0D6E0"), ("38%", "#F4F6F9"), ("100%", "#BEC5D0")]
    eb_stops = [("0%", "#16191F"), ("40%", "#3D434F"), ("100%", "#101217")]

    t_w, t_b, t_s, geom = taiji_paths(cx, cy, R, 2.0)
    p_out, q_out = geom["p_out"], geom["q_out"]

    g_rad = math.radians(GRAIN_ANGLE)
    ux, uy = math.cos(g_rad), math.sin(g_rad)
    e_rad = math.radians(GRAIN_ANGLE + 90.0)
    ex, ey = math.cos(e_rad), math.sin(e_rad)

    unit_s = R / 256.0
    m_dx, m_dy = 44.0 * unit_s, 36.0 * unit_s
    seal_sw = (2.2 if is_small_tier else (1.8 if target_px <= 128 else 1.4)) * unit_s

    w_str, w_cnt = build_streaks(
        cx=cx, cy=cy, R=R, eye_r=eye_r, span_u=R * 1.08, span_v=R * 1.04,
        angle_deg=GRAIN_ANGLE, seed=4211 + target_px, counts=main_cnt,  # type: ignore[arg-type]
        tone="white", target_px=target_px, is_main=True, is_small=is_small_tier,
    )
    b_str, b_cnt = build_streaks(
        cx=cx, cy=cy, R=R, eye_r=eye_r, span_u=R * 1.08, span_v=R * 1.04,
        angle_deg=GRAIN_ANGLE, seed=4229 + target_px, counts=main_cnt,  # type: ignore[arg-type]
        tone="black", target_px=target_px, is_main=True, is_small=is_small_tier,
    )
    ew_str, ew_cnt = build_streaks(
        cx=eye_wx, cy=eye_wy, R=R, eye_r=eye_r, span_u=eye_r * 1.32, span_v=eye_r - 10.5 * unit_s,
        angle_deg=GRAIN_ANGLE + 90.0, seed=4353 + target_px, counts=eye_cnt,  # type: ignore[arg-type]
        tone="white", target_px=target_px, is_main=False, is_small=is_small_tier,
    )
    eb_str, eb_cnt = build_streaks(
        cx=eye_bx, cy=eye_by, R=R, eye_r=eye_r, span_u=eye_r * 1.32, span_v=eye_r - 10.5 * unit_s,
        angle_deg=GRAIN_ANGLE + 90.0, seed=4371 + target_px, counts=eye_cnt,  # type: ignore[arg-type]
        tone="black", target_px=target_px, is_main=False, is_small=is_small_tier,
    )

    hex_w_d = hex_path(eye_wx, eye_wy, eye_r, 0.12)
    hex_b_d = hex_path(eye_bx, eye_by, eye_r, 0.12)

    clearance = 5.0 if is_small_px else 4.0
    wrench_d, groove_d = build_r3_ibeam_paths(eye_r, clearance, is_small_px)
    use_groove = target_px >= 48
    use_shadow = include_shadow_filter and (target_px >= 48)

    shadow_def = (
        '<filter id="soft-shadow" x="-18%" y="-18%" width="136%" height="142%">'
        '<feDropShadow dx="0" dy="1.8" stdDeviation="2.8" flood-color="#000000" flood-opacity="0.24"/>'
        "</filter>"
        if use_shadow
        else ""
    )
    shadow_attr = ' filter="url(#soft-shadow)"' if use_shadow else ""

    def stops_xml(stops: list[tuple[str, str]]) -> str:
        return "\n      ".join(f'<stop offset="{off}" stop-color="{col}"/>' for off, col in stops)

    groove_grad = (
        f'<linearGradient id="groove" gradientUnits="userSpaceOnUse" x1="0" y1="-8.5" x2="0" y2="8.5">'
        f'<stop offset="0%" stop-color="{GROOVE_STOPS[0]}"/>'
        f'<stop offset="50%" stop-color="{GROOVE_STOPS[1]}"/>'
        f'<stop offset="100%" stop-color="{GROOVE_STOPS[2]}"/>'
        f'</linearGradient>'
        if use_groove
        else ""
    )
    groove_xml = f'\n    <path d="{groove_d}" fill="url(#groove)"/>' if use_groove else ""

    base_group = f"""
  <g clip-path="url(#orb-clip)">
    <path d="{t_b}" fill="url(#pb)"/>
    <path d="{t_s}" fill="none" stroke="url(#pb)" stroke-width="{fmt(seal_sw)}" stroke-linecap="butt"/>
    <g clip-path="url(#black-clip)" mask="url(#black-mask)">
      {b_str}
    </g>
    <path d="{t_w}" fill="url(#pw)"/>
    <g clip-path="url(#white-clip)" mask="url(#white-mask)">
      {w_str}
    </g>
    <path d="{hex_b_d}" fill="url(#eb)"/>
    <g clip-path="url(#eb-clip)">
      {eb_str}
    </g>
  </g>
  <path d="{hex_w_d}" transform="rotate({fmt(WRENCH_DEG)},{fmt(eye_wx)},{fmt(eye_wy)})" fill="url(#ew)"/>
  <g clip-path="url(#ew-clip)">
    {ew_str}
  </g>"""

    wrench_group = f"""
  <g transform="translate({fmt(eye_wx)},{fmt(eye_wy)}) rotate({fmt(WRENCH_DEG)})"{shadow_attr}>
    <path d="{wrench_d}" fill="url(#plast)"/>{groove_xml}
  </g>"""

    body = ""
    if layer in ("all", "base"):
        body += base_group
    if layer in ("all", "wrench"):
        body += wrench_group

    svg = f"""<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" width="{target_px}" height="{target_px}">
  <!-- dnc_config R3 I-beam wrench + P2 matte plastic ({target_px}px optical tier, sqrt(n)={density_scale:.2f}, plate +42 deg, eyes +132 deg) -->
  <defs>
    <linearGradient id="pw" gradientUnits="userSpaceOnUse" x1="{fmt(cx - R * ux)}" y1="{fmt(cy - R * uy)}" x2="{fmt(cx + R * ux)}" y2="{fmt(cy + R * uy)}">
      {stops_xml(pw_stops)}
    </linearGradient>
    <linearGradient id="pb" gradientUnits="userSpaceOnUse" x1="{fmt(cx - R * ux)}" y1="{fmt(cy - R * uy)}" x2="{fmt(cx + R * ux)}" y2="{fmt(cy + R * uy)}">
      {stops_xml(pb_stops)}
    </linearGradient>
    <linearGradient id="ew" gradientUnits="userSpaceOnUse" x1="{fmt(eye_wx - eye_r * ex)}" y1="{fmt(eye_wy - eye_r * ey)}" x2="{fmt(eye_wx + eye_r * ex)}" y2="{fmt(eye_wy + eye_r * ey)}">
      {stops_xml(ew_stops)}
    </linearGradient>
    <linearGradient id="eb" gradientUnits="userSpaceOnUse" x1="{fmt(eye_bx - eye_r * ex)}" y1="{fmt(eye_by - eye_r * ey)}" x2="{fmt(eye_bx + eye_r * ex)}" y2="{fmt(eye_by + eye_r * ey)}">
      {stops_xml(eb_stops)}
    </linearGradient>
    <linearGradient id="plast" gradientUnits="userSpaceOnUse" x1="0" y1="-58" x2="0" y2="58">
      <stop offset="0%" stop-color="{PLASTIC_STOPS[0]}"/>
      <stop offset="50%" stop-color="{PLASTIC_STOPS[1]}"/>
      <stop offset="100%" stop-color="{PLASTIC_STOPS[2]}"/>
    </linearGradient>
    {groove_grad}
    {shadow_def}
    <linearGradient id="mask-w" gradientUnits="userSpaceOnUse" x1="{fmt(p_out[0])}" y1="{fmt(p_out[1])}" x2="{fmt(p_out[0] - m_dx)}" y2="{fmt(p_out[1] + m_dy)}">
      <stop offset="0%" stop-color="#000000"/>
      <stop offset="40%" stop-color="#777777"/>
      <stop offset="100%" stop-color="#FFFFFF"/>
    </linearGradient>
    <linearGradient id="mask-b" gradientUnits="userSpaceOnUse" x1="{fmt(q_out[0])}" y1="{fmt(q_out[1])}" x2="{fmt(q_out[0] + m_dx)}" y2="{fmt(q_out[1] - m_dy)}">
      <stop offset="0%" stop-color="#000000"/>
      <stop offset="40%" stop-color="#777777"/>
      <stop offset="100%" stop-color="#FFFFFF"/>
    </linearGradient>
    <mask id="white-mask" maskUnits="userSpaceOnUse">
      <circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="{fmt(R)}" fill="url(#mask-w)"/>
    </mask>
    <mask id="black-mask" maskUnits="userSpaceOnUse">
      <circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="{fmt(R)}" fill="url(#mask-b)"/>
    </mask>
    <clipPath id="orb-clip"><circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="{fmt(R)}"/></clipPath>
    <clipPath id="white-clip"><path d="{t_w}"/></clipPath>
    <clipPath id="black-clip"><path d="{t_b}"/></clipPath>
    <clipPath id="ew-clip"><path d="{hex_w_d}" transform="rotate({fmt(WRENCH_DEG)},{fmt(eye_wx)},{fmt(eye_wy)})"/></clipPath>
    <clipPath id="eb-clip"><path d="{hex_b_d}"/></clipPath>
  </defs>
  {body}
</svg>
"""
    return svg, {"white": w_cnt, "black": b_cnt, "eye_w": ew_cnt, "eye_b": eb_cnt}


def svg_to_rgba(svg_str: str, size: int) -> Image.Image:
    raw = cairosvg.svg2png(bytestring=svg_str.encode("utf-8"), output_width=size, output_height=size)
    return Image.open(BytesIO(raw)).convert("RGBA")


def render_with_shadow(target_px: int) -> tuple[Image.Image, dict[str, int]]:
    """Render target_px with accurate soft Gaussian shadow at >=48px."""
    if target_px < 48:
        svg_s, cnt = build_svg_for_size(target_px, include_shadow_filter=False, layer="all")
        return svg_to_rgba(svg_s, target_px), cnt

    base_s, cnt = build_svg_for_size(target_px, include_shadow_filter=False, layer="base")
    wrench_s, _ = build_svg_for_size(target_px, include_shadow_filter=False, layer="wrench")
    base = svg_to_rgba(base_s, target_px)
    wrench = svg_to_rgba(wrench_s, target_px)

    scale = target_px / 512.0
    blur_r = max(0.8, 2.8 * scale)
    dy = max(1, int(round(1.8 * scale)))
    shadow_a = wrench.getchannel("A").filter(ImageFilter.GaussianBlur(radius=blur_r))
    shadow_a = shadow_a.point(lambda p: int(p * 0.24))
    shadow_layer = Image.new("RGBA", (target_px, target_px), (0, 0, 0, 0))
    shadow_layer.putalpha(shadow_a)

    out = base.copy()
    out.alpha_composite(shadow_layer, (0, dy))
    out.alpha_composite(wrench)
    return out, cnt


def encode_dib_entry(im: Image.Image) -> bytes:
    im = im.convert("RGBA")
    w, h = im.size
    and_stride = ((w + 31) // 32) * 4
    xor_size = w * h * 4
    and_size = and_stride * h
    header = struct.pack(
        "<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, xor_size + and_size, 0, 0, 0, 0
    )
    pixels = im.load()
    xor_buf = bytearray(xor_size)
    and_buf = bytearray(and_size)
    pos = 0
    for y in range(h - 1, -1, -1):
        row_off = (h - 1 - y) * and_stride
        for x in range(w):
            r, g, b, a = pixels[x, y]
            xor_buf[pos] = b
            xor_buf[pos + 1] = g
            xor_buf[pos + 2] = r
            xor_buf[pos + 3] = a
            pos += 4
            if a == 0:
                and_buf[row_off + (x >> 3)] |= 1 << (7 - (x & 7))
    return header + bytes(xor_buf) + bytes(and_buf)


def encode_png_entry(im: Image.Image) -> bytes:
    buf = BytesIO()
    im.convert("RGBA").save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def write_ico(frames: list[Image.Image], out_path: pathlib.Path) -> list[tuple[int, str, int]]:
    entries: list[tuple[int, int, str, bytes]] = []
    for im in frames:
        w, h = im.size
        assert w == h
        if w >= 256:
            payload, fmt_lbl = encode_png_entry(im), "PNG"
        else:
            payload, fmt_lbl = encode_dib_entry(im), "DIB32"
        entries.append((w, h, fmt_lbl, payload))

    icondir = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    dir_entries = bytearray()
    payloads = bytearray()
    meta: list[tuple[int, str, int]] = []
    for w, h, fmt_lbl, data in entries:
        bw = 0 if w >= 256 else w
        bh = 0 if h >= 256 else h
        dir_entries += struct.pack("<BBBBHHII", bw, bh, 0, 0, 1, 32, len(data), offset)
        payloads += data
        offset += len(data)
        meta.append((w, fmt_lbl, len(data)))
    out_path.write_bytes(icondir + bytes(dir_entries) + bytes(payloads))
    return meta


def decode_ico_frames(ico_path: pathlib.Path) -> list[Image.Image]:
    data = ico_path.read_bytes()
    reserved, img_type, count = struct.unpack_from("<HHH", data, 0)
    assert reserved == 0 and img_type == 1
    frames: list[Image.Image] = []
    for i in range(count):
        bw, bh, cc, res, planes, bpp, size, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        w = 256 if bw == 0 else bw
        h = 256 if bh == 0 else bh
        blob = data[offset:offset + size]
        if blob[:8] == b"\x89PNG\r\n\x1a\n":
            im = Image.open(BytesIO(blob)).convert("RGBA")
        else:
            bi_size, bi_w, bi_h, bi_planes, bi_bc, bi_comp = struct.unpack_from("<IiiHHI", blob, 0)
            assert bi_size == 40 and bi_w == w and bi_h == h * 2 and bi_bc == 32 and bi_comp == 0
            im = Image.new("RGBA", (w, h))
            px = im.load()
            pos = 40
            for y in range(h - 1, -1, -1):
                for x in range(w):
                    b, g, r, a = blob[pos], blob[pos + 1], blob[pos + 2], blob[pos + 3]
                    px[x, y] = (r, g, b, a)
                    pos += 4
        assert im.size == (w, h)
        frames.append(im)
    return frames


def paste_centered(canvas: Image.Image, fg: Image.Image, box: tuple[int, int, int, int]) -> None:
    x0, y0, x1, y1 = box
    canvas.alpha_composite(fg, (x0 + (x1 - x0 - fg.width) // 2, y0 + (y1 - y0 - fg.height) // 2))


def validate_ceiling(svg_path: pathlib.Path, png_path: pathlib.Path, im_1024: Image.Image) -> None:
    root = ET.fromstring(svg_path.read_text(encoding="utf-8"))
    tags = {e.tag.split("}")[-1] for e in root.iter()}
    assert "text" not in tags and "rect" not in tags and "radialGradient" not in tags
    assert im_1024.size == (CEIL_SIZE, CEIL_SIZE)
    for cx, cy in ((0, 0), (CEIL_SIZE - 1, 0), (0, CEIL_SIZE - 1), (CEIL_SIZE - 1, CEIL_SIZE - 1)):
        assert im_1024.getpixel((cx, cy))[3] == 0
    bbox = im_1024.getchannel("A").getbbox()
    assert bbox is not None
    assert bbox == (0, 0, CEIL_SIZE, CEIL_SIZE), f"Unexpected 1024px bbox: {bbox}"
    n_paths = sum(1 for e in root.iter() if e.tag.split("}")[-1] == "path")
    print(f"[OK] {svg_path.name}: {svg_path.stat().st_size/1024:.1f} KB, paths={n_paths}, tags={sorted(tags)}")
    print(f"[OK] {png_path.name}: {png_path.stat().st_size/1024:.1f} KB, 1024x1024 RGBA, bbox={bbox}")


def build_verify_sheet(
    extracted: list[Image.Image],
    ico_meta: list[tuple[int, str, int]],
    main_by_size: dict[int, Image.Image],
    im_1024: Image.Image,
    counts_1024: dict[str, int],
) -> None:
    W, H = 1520, 1380
    sheet = Image.new("RGBA", (W, H), (239, 241, 245, 255))
    draw = ImageDraw.Draw(sheet)
    font_t = ImageFont.truetype("msyh.ttc", 22)
    font = ImageFont.truetype("msyh.ttc", 16)
    font_s = ImageFont.truetype("msyh.ttc", 12)

    draw.rectangle([0, 0, W, 88], fill=(224, 228, 235, 255))
    draw.text((28, 16), "dnc_config 图标包 (.ico) 回读校验 + 1024px 母版预览（R3 凹槽修长机械扳手）", fill=(18, 20, 24, 255), font=font_t)
    draw.text(
        (28, 52),
        "上方三行帧均从 dnc_config.ico 反向解析解码（验证 Y 轴、R/B 通道、Alpha 与 AND 掩码）；下方为 1024px 细节裁切与 dnc.ico 并排盲测",
        fill=(70, 74, 82, 255),
        font=font_s,
    )

    ordered = list(reversed(list(zip(extracted, ico_meta))))
    bgs = [
        ("白底 #FFFFFF", (255, 255, 255, 255), (42, 44, 48, 255), 108, 396),
        ("中灰 #808080", (128, 128, 128, 255), (255, 255, 255, 255), 406, 694),
        ("深底 #1A1A1A", (26, 28, 32, 255), (225, 228, 232, 255), 704, 992),
    ]
    slots: list[tuple[int, int]] = []
    cur_x = 0
    for _, (sz, _, _) in ordered:
        slot_w = max(sz, 58)
        slots.append((cur_x, slot_w))
        cur_x += slot_w + (34 if sz >= 64 else 24)
    total_w = cur_x - 24
    start_x = 136 + (W - 28 - 136 - total_w) // 2

    for lbl, bg_col, txt_col, y0, y1 in bgs:
        draw.rectangle([28, y0, W - 28, y1], fill=bg_col, outline=(190, 194, 200, 255))
        draw.text((40, y0 + 12), lbl, fill=txt_col, font=font_s)
        for (im, (sz, fmt_lbl, _)), (sx, slot_w) in zip(ordered, slots):
            x0 = start_x + sx
            paste_centered(sheet, im, (x0, y0 + 6, x0 + slot_w, y1 - 28))
            tag = f"{sz}px ({'PNG' if fmt_lbl == 'PNG' else 'DIB'})"
            tw = draw.textlength(tag, font=font_s)
            draw.text((x0 + (slot_w - tw) / 2, y1 - 24), tag, fill=txt_col, font=font_s)

    # Bottom band
    by0, by1 = 1012, 1356
    draw.rectangle([28, by0, W - 28, by1], fill=(228, 231, 236, 255), outline=(190, 194, 200, 255))
    draw.text(
        (44, by0 + 10),
        f"上限母版 — dnc_config.svg / dnc_config.png (1024×1024  {counts_1024['white']}条/半  阵眼{counts_1024['eye_w']}条  R3 + P2 哑光塑料)",
        fill=(22, 24, 28, 255),
        font=font,
    )

    ov = im_1024.resize((240, 240), Image.LANCZOS)
    draw.rectangle([44, by0 + 44, 296, by0 + 296], fill=(128, 128, 128, 255), outline=(96, 100, 108, 255))
    paste_centered(sheet, ov, (44, by0 + 44, 296, by0 + 296))
    draw.text((44, by0 + 304), "整图缩略 (中灰底)", fill=(62, 66, 74, 255), font=font_s)

    # 1:1 jaw-to-hex crop from 1024x1024 (430x252)
    c1_box = (275, 165, 705, 417)
    crop1 = Image.new("RGBA", (430, 252), (128, 128, 128, 255))
    crop1.alpha_composite(im_1024.crop(c1_box))
    draw.rectangle([314, by0 + 44, 744, by0 + 296], outline=(96, 100, 108, 255))
    sheet.alpha_composite(crop1, (314, by0 + 44))
    draw.text((314, by0 + 304), "1:1 裁切 — 钳口与 +15° 六角阵眼贴合", fill=(62, 66, 74, 255), font=font_s)

    # 1:1 recessed I-beam groove & flat butt crop from 1024x1024 (340x252)
    c2_box = (0, 560, 340, 812)
    crop2 = Image.new("RGBA", (340, 252), (128, 128, 128, 255))
    crop2.alpha_composite(im_1024.crop(c2_box))
    draw.rectangle([762, by0 + 44, 1102, by0 + 296], outline=(96, 100, 108, 255))
    sheet.alpha_composite(crop2, (762, by0 + 44))
    draw.text((762, by0 + 304), "1:1 裁切 — 哑光工字槽与平头柄端", fill=(62, 66, 74, 255), font=font_s)

    # Side-by-side blind test: dnc.ico vs dnc_config.ico (48 / 32 / 16px)
    cfg_by_size = {im.size[0]: im for im in extracted}
    bx_x0, bx_x1 = 1120, 1476
    for bi, (blbl, bg_c, tc, sc, yy0, yy1) in enumerate([
        ("深底并排 #191919", (25, 25, 25, 255), (238, 240, 244, 255), (156, 162, 172, 255), by0 + 44, by0 + 166),
        ("浅底并排 #F3F3F3", (243, 243, 243, 255), (26, 28, 32, 255), (96, 102, 112, 255), by0 + 174, by0 + 296),
    ]):
        draw.rectangle([bx_x0, yy0, bx_x1, yy1], fill=bg_c, outline=(150, 154, 162, 255))
        draw.text((bx_x0 + 10, yy0 + 6), blbl, fill=sc, font=font_s)
        # 48px, 32px, 16px pairs
        cols_x = [bx_x0 + 14, bx_x0 + 144, bx_x0 + 258]
        for (sz, cx0) in zip((48, 32, 16), cols_x):
            im_m = main_by_size[sz]
            im_c = cfg_by_size[sz]
            y_mid = yy0 + 34 + (62 - sz) // 2
            sheet.alpha_composite(im_m, (cx0, y_mid))
            sheet.alpha_composite(im_c, (cx0 + sz + 10, y_mid))
            draw.text((cx0, yy1 - 20), f"{sz}px (dnc/cfg)", fill=sc, font=font_s)
    draw.text((bx_x0, by0 + 304), "主程序 dnc.ico vs 配置程序 dnc_config.ico", fill=(62, 66, 74, 255), font=font_s)

    sheet.save(VERIFY_PNG)
    print(f"[OK] Saved verification sheet -> {VERIFY_PNG}")


def main() -> None:
    ARTIFACT_DIR.mkdir(parents=True, exist_ok=True)
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    # 1. Build 10 dedicated optical frames for Windows .ico
    frames: list[Image.Image] = []
    for sz in ICO_SIZES:
        im, cnt = render_with_shadow(sz)
        assert im.size == (sz, sz)
        for cx, cy in ((0, 0), (sz - 1, 0), (0, sz - 1), (sz - 1, sz - 1)):
            assert im.getpixel((cx, cy))[3] == 0, f"Frame {sz}px corner ({cx},{cy}) not transparent"
        frames.append(im)
        print(
            f"  [FRAME {sz:3d}px] lines(W={cnt['white']:2d}, B={cnt['black']:2d}, "
            f"eW={cnt['eye_w']:2d}, eB={cnt['eye_b']:2d}), groove={'ON' if sz>=48 else 'OFF'}, shadow={'ON' if sz>=48 else 'OFF'}"
        )

    ico_meta = write_ico(frames, ICO_PATH)
    print(f"[OK] {ICO_PATH.name}: {ICO_PATH.stat().st_size / 1024:.1f} KB, {len(ico_meta)} frames")
    for sz, fmt_lbl, bsize in ico_meta:
        print(f"    - {sz:3d}x{sz:<3d} {fmt_lbl:5s} {bsize:6d} bytes")

    # 2. Upper-limit ceiling SVG & 1024x1024 PNG
    svg_1024, counts_1024 = build_svg_for_size(CEIL_SIZE, include_shadow_filter=True, layer="all")
    CEIL_SVG_PATH.write_text(svg_1024, encoding="utf-8")
    im_1024, _ = render_with_shadow(CEIL_SIZE)
    im_1024.save(CEIL_PNG_PATH, format="PNG", optimize=True)
    validate_ceiling(CEIL_SVG_PATH, CEIL_PNG_PATH, im_1024)

    # 3. Round-trip decode & Pillow check
    extracted = decode_ico_frames(ICO_PATH)
    assert len(extracted) == len(ICO_SIZES)
    for orig, dec in zip(frames, extracted):
        assert orig.size == dec.size and orig.tobytes() == dec.tobytes()
    print("[OK] ICO binary round-trip pixel-identical across all 10 frames")

    assert len(extracted) == 10

    main_frames = decode_ico_frames(MAIN_ICO_PATH)
    main_by_size = {im.size[0]: im for im in main_frames}
    for frame in extracted:
        size = frame.width
        bounds = frame.getchannel("A").getbbox()
        assert bounds == main_by_size[size].getchannel("A").getbbox() == (0, 0, size, size)
        print(f"{size}px config and main: {bounds}")
    build_verify_sheet(extracted, ico_meta, main_by_size, im_1024, counts_1024)


if __name__ == "__main__":
    main()
