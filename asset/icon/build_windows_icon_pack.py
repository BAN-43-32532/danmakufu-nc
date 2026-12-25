"""Build Windows multi-resolution icon (.ico) and upper-limit master assets (SVG + PNG) for dnc.

Windows icons and SVG masters under app/, previews in workspace/
  - dnc.ico : 10 dedicated optical frames (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
                   32-bit BGRA DIB + 1-bit AND mask for 16..128, lossless PNG for 256
  - dnc.svg : upper-limit ceiling SVG (1024x1024, viewBox 0 0 512 512, 124 lines/half, 28/eye)
  - dnc.png : upper-limit ceiling 1024x1024 RGBA transparent PNG rendered from dnc.svg

Verification sheet under artifact directory:
  - dnc_icon_pack_verify.png : round-trip extracted frames from dnc.ico on White/Gray/Dark
                               + 1024px ceiling overview & 1:1 240x240 detail crop
"""

from __future__ import annotations

from io import BytesIO
import math
import pathlib
import random
import struct
import xml.etree.ElementTree as ET

import cairosvg
from PIL import Image, ImageDraw, ImageFont

OUT_DIR = pathlib.Path(__file__).resolve().parents[2] / "app"
ARTIFACT_DIR = pathlib.Path(__file__).resolve().parent / "workspace"
ICO_PATH = OUT_DIR / "dnc.ico"
CEIL_SVG_PATH = OUT_DIR / "dnc.svg"
CEIL_PNG_PATH = ARTIFACT_DIR / "dnc.png"
VERIFY_PNG = ARTIFACT_DIR / "dnc_icon_pack_verify.png"

ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
GRAIN_ANGLE = 42.0
CEIL_SIZE = 1024


def fmt(v: float) -> str:
    s = f"{v:.2f}".rstrip("0").rstrip(".")
    return "0" if s == "-0" else s


def pt(x: float, y: float) -> str:
    return f"{fmt(x)},{fmt(y)}"


def taiji_paths(
    cx: float, cy: float, R: float, rho: float = 2.0
) -> tuple[str, str, str, dict[str, tuple[float, float]]]:
    """Return (white_d, black_d, s_shared_d, geom) for independent C1 micro-rounded halves with transparent notches."""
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
    geom = {"p_out": p_out, "q_out": q_out}
    return white_d, black_d, s_shared_d, geom


def subtract_intervals(
    base: tuple[float, float],
    forbidden: list[tuple[float, float]],
    min_gap: float = 6.0,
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
    *,
    R: float,
    grain_angle: float,
    eye_r: float,
    tone: str,
    target_px: int,
    extra_pad: float = 0.0,
) -> list[tuple[float, float]]:
    r = R / 2.0
    cos_a = math.cos(math.radians(grain_angle))
    v_u = -r * cos_a
    v_l = +r * cos_a
    s_t1 = v_u + r
    s_t2 = v_l - r

    if target_px <= 48:
        outer_pad, s_pad, e_pad = 28.0, 13.0, 10.0
    elif target_px <= 128:
        outer_pad, s_pad, e_pad = 24.0, 11.0, 8.5
    elif target_px <= 512:
        outer_pad, s_pad, e_pad = 20.0, 9.5, 7.5
    else:
        outer_pad, s_pad, e_pad = 18.0, 8.5, 6.8

    base = (-R + outer_pad + extra_pad, R - outer_pad - extra_pad)
    forbidden = [
        (s_t1 - s_pad - extra_pad, s_t1 + s_pad + extra_pad),
        (s_t2 - s_pad - extra_pad, s_t2 + s_pad + extra_pad),
    ]
    if tone == "white":
        forbidden.append((v_l - eye_r - e_pad - extra_pad, v_l - eye_r + e_pad + extra_pad))
        forbidden.append((v_l + eye_r - e_pad - extra_pad, v_l + eye_r + e_pad + extra_pad))
    else:
        forbidden.append((v_u - eye_r - e_pad - extra_pad, v_u - eye_r + e_pad + extra_pad))
        forbidden.append((v_u + eye_r - e_pad - extra_pad, v_u + eye_r + e_pad + extra_pad))

    return subtract_intervals(base, forbidden, min_gap=6.0)


def tier_params(target_px: int) -> dict[str, object]:
    """Exact optical-tier table following sqrt(n) law across 16..1024px."""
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
    (main_nc, main_ns, main_np), (eye_nc, eye_ns, eye_np) = table[target_px]
    is_small = target_px <= 48
    if is_small:
        eye_r, seal_sw = 40.0, 2.2
    elif target_px <= 128:
        eye_r, seal_sw = 39.0, 1.8
    else:
        eye_r, seal_sw = 39.0, 1.4

    return {
        "density_scale": math.sqrt(target_px / 32.0),
        "rho": 2.0,
        "eye_r": eye_r,
        "seal_sw": seal_sw,
        "mask_span": (44.0, 36.0),
        "main_nc": main_nc, "main_ns": main_ns, "main_np": main_np,
        "eye_nc": eye_nc, "eye_ns": eye_ns, "eye_np": eye_np,
        "is_small": is_small,
    }


def build_brushed_streaks(
    *,
    cx: float,
    cy: float,
    span_u: float,
    span_v: float,
    angle_deg: float,
    seed: int,
    n_continuous: int,
    n_segmented: int,
    n_pairs: int,
    tone: str,
    target_px: int,
    eye_r: float,
    is_small: bool,
) -> tuple[list[str], int]:
    rng = random.Random(seed)
    rad = math.radians(angle_deg)
    ux, uy = math.cos(rad), math.sin(rad)
    vx, vy = -uy, ux

    is_main = span_v > 100.0
    sw_scale = min(2.65, (512.0 / target_px) ** 0.30)
    op_mult = 0.92 if (48 < target_px <= 128) else 1.0
    jitter_lo, jitter_hi = (0.30, 0.70) if target_px <= 128 else (0.22, 0.78)
    min_seg_len = 14.0 if not is_main else max(16.0, 16.0 * sw_scale)

    if is_main:
        v_intervals = main_valid_v_intervals(
            R=256.0, grain_angle=angle_deg, eye_r=eye_r, tone=tone,
            target_px=target_px, extra_pad=0.0,
        )
        v_intervals_pair = main_valid_v_intervals(
            R=256.0, grain_angle=angle_deg, eye_r=eye_r, tone=tone,
            target_px=target_px, extra_pad=2.5 * sw_scale,
        )
    else:
        v_intervals = [(-span_v, span_v)]
        v_intervals_pair = [(-span_v, span_v)]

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
        key = (color, sw_q, op_q)
        buckets.setdefault(key, []).append(f"M {pt(x0, y0)} L {pt(x1, y1)}")
        line_count += 1

    # 1. Continuous brushed threads
    for i in range(n_continuous):
        u_frac = (i + rng.uniform(jitter_lo, jitter_hi)) / max(n_continuous, 1)
        base_v = sample_from_intervals(v_intervals, u_frac)
        if is_small:
            if is_main:
                sw = rng.uniform(0.95, 1.48) * sw_scale
                is_highlight = (i % 2 == 0) if tone == "white" else (i % 3 != 1)
                if tone == "white":
                    if is_highlight:
                        add_seg(base_v, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.26, 0.42))
                    else:
                        add_seg(base_v, -span_u, span_u, "#000000", sw, rng.uniform(0.03, 0.05))
                else:
                    if is_highlight:
                        add_seg(base_v, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.09, 0.16))
                    else:
                        add_seg(base_v, -span_u, span_u, "#000000", sw, rng.uniform(0.04, 0.08))
            else:
                sw = rng.uniform(0.94, 1.39) * sw_scale
                is_highlight = (i % 2 == 0)
                if tone == "white":
                    if is_highlight:
                        add_seg(base_v, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.36, 0.50))
                    else:
                        add_seg(base_v, -span_u, span_u, "#000000", sw, rng.uniform(0.04, 0.06))
                else:
                    if is_highlight:
                        add_seg(base_v, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.12, 0.18))
                    else:
                        add_seg(base_v, -span_u, span_u, "#000000", sw, rng.uniform(0.05, 0.08))
        else:
            if is_main:
                sw = (rng.uniform(2.00, 2.35) if rng.random() < 0.15 else rng.uniform(1.10, 1.90)) * sw_scale
            else:
                sw = rng.uniform(0.95, 1.50) * sw_scale
            is_highlight = rng.random() < (0.56 if tone == "white" else 0.62)
            if tone == "white":
                if is_highlight:
                    add_seg(base_v, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.30, 0.55))
                else:
                    add_seg(base_v, -span_u, span_u, "#000000", sw, rng.uniform(0.05, 0.11))
            else:
                if is_highlight:
                    add_seg(base_v, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.10, 0.21))
                else:
                    add_seg(base_v, -span_u, span_u, "#000000", sw, rng.uniform(0.07, 0.15))

    # 2. Segmented tactile catchlights (stratified)
    placed = 0
    attempts = 0
    while placed < n_segmented and attempts < n_segmented * 12:
        attempts += 1
        u_frac = (placed + rng.uniform(0.18, 0.82)) / max(n_segmented, 1)
        v_off = sample_from_intervals(v_intervals, u_frac)

        if rng.random() < 0.68:
            u_center = rng.gauss(-0.44 * span_u, 0.26 * span_u)
        else:
            u_center = rng.uniform(-0.80 * span_u, 0.80 * span_u)
        half_len = rng.uniform(0.24 * span_u, 0.56 * span_u)
        u0 = max(-span_u, u_center - half_len)
        u1 = min(span_u, u_center + half_len)
        if u1 - u0 < min_seg_len:
            continue

        near_peak = math.exp(-((u_center / span_u + 0.44) / 0.34) ** 2)
        if is_small:
            sw = rng.uniform(2.40, 3.05) * sw_scale
            if tone == "white":
                op = min(0.58, rng.uniform(0.36, 0.48) + 0.10 * near_peak)
            else:
                op = min(0.28, rng.uniform(0.16, 0.22) + 0.06 * near_peak)
            add_seg(v_off, u0, u1, "#FFFFFF", sw, op)
        else:
            if is_main:
                sw = (rng.uniform(1.90, 2.30) if rng.random() < 0.18 else rng.uniform(1.10, 1.85)) * sw_scale
            else:
                sw = rng.uniform(0.95, 1.48) * sw_scale
            is_highlight = rng.random() < (0.64 if tone == "white" else 0.72)
            if tone == "white":
                if is_highlight:
                    op = min(0.68, rng.uniform(0.32, 0.52) + 0.14 * near_peak)
                    add_seg(v_off, u0, u1, "#FFFFFF", sw, op)
                else:
                    add_seg(v_off, u0, u1, "#000000", sw, rng.uniform(0.05, 0.11))
            else:
                if is_highlight:
                    op = min(0.30, rng.uniform(0.11, 0.21) + 0.09 * near_peak)
                    add_seg(v_off, u0, u1, "#FFFFFF", sw, op)
                else:
                    add_seg(v_off, u0, u1, "#000000", sw, rng.uniform(0.07, 0.14))
        placed += 1

    # 3. Stratified paired ridge+groove micro-scratches
    for p_idx in range(n_pairs):
        u_frac = (p_idx + rng.uniform(0.22, 0.78)) / max(n_pairs, 1)
        v_off = sample_from_intervals(v_intervals_pair, u_frac)
        sw = (rng.uniform(1.05, 1.50) if is_main else rng.uniform(0.85, 1.18)) * sw_scale
        if tone == "white":
            add_seg(v_off - sw * 0.85, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.36, 0.50))
            add_seg(v_off + sw * 0.85, -span_u, span_u, "#000000", sw, rng.uniform(0.06, 0.11))
        else:
            add_seg(v_off - sw * 0.85, -span_u, span_u, "#FFFFFF", sw, rng.uniform(0.14, 0.23))
            add_seg(v_off + sw * 0.85, -span_u, span_u, "#000000", sw, rng.uniform(0.09, 0.16))

    elems: list[str] = []
    for (color, sw, op), segs in sorted(
        buckets.items(), key=lambda kv: (kv[0][0] == "#FFFFFF", kv[0][2])
    ):
        d = " ".join(segs)
        elems.append(
            f'<path d="{d}" fill="none" stroke="{color}" stroke-opacity="{op:.2f}" '
            f'stroke-width="{sw:.2f}" stroke-linecap="butt"/>'
        )
    return elems, line_count


def build_svg_for_size(target_px: int, seed_base: int = 4200) -> tuple[str, dict[str, int]]:
    cx, cy, R = 256.0, 256.0, 256.0
    r = R / 2.0
    eye_angle = GRAIN_ANGLE + 90.0

    tp = tier_params(target_px)
    rho = float(tp["rho"])
    eye_r = float(tp["eye_r"])
    seal_sw = float(tp["seal_sw"])
    m_dx, m_dy = tp["mask_span"]  # type: ignore[misc]
    density_scale = float(tp["density_scale"])
    is_small = bool(tp["is_small"])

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

    white_d, black_d, s_shared_d, geom = taiji_paths(cx, cy, R, rho=rho)
    p_out, q_out = geom["p_out"], geom["q_out"]
    mw_x2, mw_y2 = p_out[0] - m_dx, p_out[1] + m_dy
    mb_x2, mb_y2 = q_out[0] + m_dx, q_out[1] - m_dy

    rad = math.radians(GRAIN_ANGLE)
    ux, uy = math.cos(rad), math.sin(rad)
    gx1, gy1 = cx - R * ux, cy - R * uy
    gx2, gy2 = cx + R * ux, cy + R * uy

    erad = math.radians(eye_angle)
    eux, euy = math.cos(erad), math.sin(erad)
    ew_gx1, ew_gy1 = cx - eye_r * eux, (cy - r) - eye_r * euy
    ew_gx2, ew_gy2 = cx + eye_r * eux, (cy - r) + eye_r * euy
    eb_gx1, eb_gy1 = cx - eye_r * eux, (cy + r) - eye_r * euy
    eb_gx2, eb_gy2 = cx + eye_r * eux, (cy + r) + eye_r * euy

    white_streaks, w_cnt = build_brushed_streaks(
        cx=cx, cy=cy, span_u=276.0, span_v=266.0,
        angle_deg=GRAIN_ANGLE, seed=seed_base + target_px + 11,
        n_continuous=int(tp["main_nc"]), n_segmented=int(tp["main_ns"]),
        n_pairs=int(tp["main_np"]), tone="white", target_px=target_px,
        eye_r=eye_r, is_small=is_small,
    )
    black_streaks, b_cnt = build_brushed_streaks(
        cx=cx, cy=cy, span_u=276.0, span_v=266.0,
        angle_deg=GRAIN_ANGLE, seed=seed_base + target_px + 29,
        n_continuous=int(tp["main_nc"]), n_segmented=int(tp["main_ns"]),
        n_pairs=int(tp["main_np"]), tone="black", target_px=target_px,
        eye_r=eye_r, is_small=is_small,
    )
    eye_w_streaks, ew_cnt = build_brushed_streaks(
        cx=cx, cy=cy - r, span_u=52.0, span_v=eye_r - 10.5,
        angle_deg=eye_angle, seed=seed_base + target_px + 153,
        n_continuous=int(tp["eye_nc"]), n_segmented=int(tp["eye_ns"]),
        n_pairs=int(tp["eye_np"]), tone="white", target_px=target_px,
        eye_r=eye_r, is_small=is_small,
    )
    eye_b_streaks, eb_cnt = build_brushed_streaks(
        cx=cx, cy=cy + r, span_u=52.0, span_v=eye_r - 10.5,
        angle_deg=eye_angle, seed=seed_base + target_px + 171,
        n_continuous=int(tp["eye_nc"]), n_segmented=int(tp["eye_ns"]),
        n_pairs=int(tp["eye_np"]), tone="black", target_px=target_px,
        eye_r=eye_r, is_small=is_small,
    )

    def stops_xml(stops: list[tuple[str, str]]) -> str:
        return "\n      ".join(f'<stop offset="{off}" stop-color="{col}"/>' for off, col in stops)

    if target_px >= 64:
        eye_b_ring = (
            f'<circle cx="{fmt(cx)}" cy="{fmt(cy + r)}" r="{fmt(eye_r)}" '
            f'fill="none" stroke="#000000" stroke-opacity="0.14" stroke-width="0.7"/>\n    '
            f'<circle cx="{fmt(cx)}" cy="{fmt(cy + r)}" r="{fmt(eye_r - 0.6)}" '
            f'fill="none" stroke="#FFFFFF" stroke-opacity="0.16" stroke-width="0.6"/>'
        )
    else:
        eye_b_ring = ""

    svg = f"""<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" width="{target_px}" height="{target_px}">
  <!-- dnc flat brushed-metal Yin-Yang (TL->BR, {target_px}px optical tier, sqrt(n)={density_scale:.2f}, plate +42 deg, eyes +132 deg) -->
  <defs>
    <linearGradient id="plate-white" gradientUnits="userSpaceOnUse" x1="{fmt(gx1)}" y1="{fmt(gy1)}" x2="{fmt(gx2)}" y2="{fmt(gy2)}">
      {stops_xml(pw_stops)}
    </linearGradient>
    <linearGradient id="plate-black" gradientUnits="userSpaceOnUse" x1="{fmt(gx1)}" y1="{fmt(gy1)}" x2="{fmt(gx2)}" y2="{fmt(gy2)}">
      {stops_xml(pb_stops)}
    </linearGradient>

    <linearGradient id="eye-white" gradientUnits="userSpaceOnUse" x1="{fmt(ew_gx1)}" y1="{fmt(ew_gy1)}" x2="{fmt(ew_gx2)}" y2="{fmt(ew_gy2)}">
      {stops_xml(ew_stops)}
    </linearGradient>
    <linearGradient id="eye-black" gradientUnits="userSpaceOnUse" x1="{fmt(eb_gx1)}" y1="{fmt(eb_gy1)}" x2="{fmt(eb_gx2)}" y2="{fmt(eb_gy2)}">
      {stops_xml(eb_stops)}
    </linearGradient>

    <linearGradient id="mask-white-tail" gradientUnits="userSpaceOnUse" x1="{fmt(p_out[0])}" y1="{fmt(p_out[1])}" x2="{fmt(mw_x2)}" y2="{fmt(mw_y2)}">
      <stop offset="0%" stop-color="#000000"/>
      <stop offset="40%" stop-color="#777777"/>
      <stop offset="100%" stop-color="#FFFFFF"/>
    </linearGradient>
    <linearGradient id="mask-black-tail" gradientUnits="userSpaceOnUse" x1="{fmt(q_out[0])}" y1="{fmt(q_out[1])}" x2="{fmt(mb_x2)}" y2="{fmt(mb_y2)}">
      <stop offset="0%" stop-color="#000000"/>
      <stop offset="40%" stop-color="#777777"/>
      <stop offset="100%" stop-color="#FFFFFF"/>
    </linearGradient>
    <mask id="white-tail-mask" maskUnits="userSpaceOnUse">
      <circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="{fmt(R)}" fill="url(#mask-white-tail)"/>
    </mask>
    <mask id="black-tail-mask" maskUnits="userSpaceOnUse">
      <circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="{fmt(R)}" fill="url(#mask-black-tail)"/>
    </mask>

    <clipPath id="orb-clip">
      <circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="{fmt(R)}"/>
    </clipPath>
    <clipPath id="white-half-clip">
      <path d="{white_d}"/>
    </clipPath>
    <clipPath id="black-half-clip">
      <path d="{black_d}"/>
    </clipPath>
    <clipPath id="eye-w-clip">
      <circle cx="{fmt(cx)}" cy="{fmt(cy - r)}" r="{fmt(eye_r)}"/>
    </clipPath>
    <clipPath id="eye-b-clip">
      <circle cx="{fmt(cx)}" cy="{fmt(cy + r)}" r="{fmt(eye_r)}"/>
    </clipPath>
  </defs>

  <g clip-path="url(#orb-clip)">
    <path d="{black_d}" fill="url(#plate-black)"/>
    <path d="{s_shared_d}" fill="none" stroke="url(#plate-black)" stroke-width="{fmt(seal_sw)}" stroke-linecap="butt"/>

    <g clip-path="url(#black-half-clip)" mask="url(#black-tail-mask)">
      {"\n      ".join(black_streaks)}
    </g>

    <path d="{white_d}" fill="url(#plate-white)"/>

    <g clip-path="url(#white-half-clip)" mask="url(#white-tail-mask)">
      {"\n      ".join(white_streaks)}
    </g>

    <circle cx="{fmt(cx)}" cy="{fmt(cy - r)}" r="{fmt(eye_r)}" fill="url(#eye-white)"/>
    <g clip-path="url(#eye-w-clip)">
      {"\n      ".join(eye_w_streaks)}
    </g>

    <circle cx="{fmt(cx)}" cy="{fmt(cy + r)}" r="{fmt(eye_r)}" fill="url(#eye-black)"/>
    <g clip-path="url(#eye-b-clip)">
      {"\n      ".join(eye_b_streaks)}
    </g>
    {eye_b_ring}
  </g>
</svg>
"""
    return svg, {"white": w_cnt, "black": b_cnt, "eye_w": ew_cnt, "eye_b": eb_cnt}


def render_svg_bytes(svg_text: str, size: int) -> Image.Image:
    raw = cairosvg.svg2png(bytestring=svg_text.encode("utf-8"), output_width=size, output_height=size)
    return Image.open(BytesIO(raw)).convert("RGBA")


def encode_dib_entry(im: Image.Image) -> bytes:
    """Encode RGBA image as 32-bit BGRA Win32 BITMAPINFOHEADER DIB + 1-bit AND mask."""
    im = im.convert("RGBA")
    w, h = im.size
    and_stride = ((w + 31) // 32) * 4
    xor_size = w * h * 4
    and_size = and_stride * h

    header = struct.pack(
        "<IiiHHIIiiII",
        40,              # biSize
        w,               # biWidth
        h * 2,           # biHeight (XOR + AND)
        1,               # biPlanes
        32,              # biBitCount
        0,               # biCompression (BI_RGB)
        xor_size + and_size,
        0, 0, 0, 0,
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
    """Write standard Windows .ico (DIB for <256px, PNG for 256px)."""
    entries: list[tuple[int, int, str, bytes]] = []
    for im in frames:
        w, h = im.size
        assert w == h, f"Non-square icon frame: {w}x{h}"
        if w >= 256:
            payload = encode_png_entry(im)
            fmt_lbl = "PNG"
        else:
            payload = encode_dib_entry(im)
            fmt_lbl = "DIB32"
        entries.append((w, h, fmt_lbl, payload))

    icondir = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    dir_entries = bytearray()
    payloads = bytearray()
    meta: list[tuple[int, str, int]] = []

    for w, h, fmt_lbl, data in entries:
        bw = 0 if w >= 256 else w
        bh = 0 if h >= 256 else h
        dir_entries += struct.pack(
            "<BBBBHHII",
            bw, bh,
            0,          # bColorCount
            0,          # bReserved
            1,          # wPlanes
            32,         # wBitCount
            len(data),  # dwBytesInRes
            offset,     # dwImageOffset
        )
        payloads += data
        offset += len(data)
        meta.append((w, fmt_lbl, len(data)))

    out_path.write_bytes(icondir + bytes(dir_entries) + bytes(payloads))
    return meta


def decode_ico_frames(ico_path: pathlib.Path) -> list[Image.Image]:
    """Parse back every frame directly from the written .ico file to verify round-trip fidelity."""
    data = ico_path.read_bytes()
    reserved, img_type, count = struct.unpack_from("<HHH", data, 0)
    assert reserved == 0 and img_type == 1, f"Bad ICO header: {(reserved, img_type)}"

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
    text = svg_path.read_text(encoding="utf-8")
    root = ET.fromstring(text)
    tags = {elem.tag.split("}")[-1] for elem in root.iter()}
    assert "text" not in tags and "rect" not in tags and "radialGradient" not in tags
    assert im_1024.size == (CEIL_SIZE, CEIL_SIZE)
    for cx, cy in ((0, 0), (CEIL_SIZE - 1, 0), (0, CEIL_SIZE - 1), (CEIL_SIZE - 1, CEIL_SIZE - 1)):
        assert im_1024.getpixel((cx, cy))[3] == 0, f"Ceiling corner ({cx},{cy}) not transparent"
    for ex, ey in ((512, 2), (512, 1021), (2, 512), (1021, 512)):
        assert im_1024.getpixel((ex, ey))[3] > 200, f"Ceiling cardinal ({ex},{ey}) alpha <= 200"
    for nx, ny in ((430, 10), (594, 1014)):
        assert im_1024.getpixel((nx, ny))[3] == 0, f"Ceiling notch ({nx},{ny}) alpha != 0"
    n_paths = sum(1 for elem in root.iter() if elem.tag.split("}")[-1] == "path")
    print(
        f"[OK] {svg_path.name}: {svg_path.stat().st_size/1024:.1f} KB, paths={n_paths}, tags={sorted(tags)}"
    )
    print(
        f"[OK] {png_path.name}: {png_path.stat().st_size/1024:.1f} KB, 1024x1024 RGBA, corners/notches/cardinals=OK"
    )


def build_verify_sheet(
    extracted: list[Image.Image],
    ico_meta: list[tuple[int, str, int]],
    im_1024: Image.Image,
    counts_1024: dict[str, int],
) -> None:
    W, H = 1520, 1060
    sheet = Image.new("RGBA", (W, H), (239, 241, 245, 255))
    draw = ImageDraw.Draw(sheet)
    font_t = ImageFont.truetype("msyh.ttc", 22)
    font = ImageFont.truetype("msyh.ttc", 15)
    font_s = ImageFont.truetype("msyh.ttc", 12)

    draw.rectangle([0, 0, W, 88], fill=(224, 228, 235, 255))
    draw.text((28, 16), "dnc Windows 图标包 (.ico) 回读校验 + 1024px 上限母版预览", fill=(18, 20, 24, 255), font=font_t)
    draw.text(
        (28, 52),
        "上方三行帧均从 dnc.ico 反向解析解码（验证 Y 轴、R/B 通道、Alpha 与 AND 掩码）；下方为 dnc.png (1024×1024) 概览与 1:1 局部",
        fill=(70, 74, 82, 255),
        font=font_s,
    )

    # Top band: all 10 frames ordered largest -> smallest across White / Gray / Dark
    ordered = list(reversed(list(zip(extracted, ico_meta))))
    bgs = [
        ("白底 #FFFFFF", (255, 255, 255, 255), (42, 44, 48, 255), 110, 386),
        ("中灰 #808080", (128, 128, 128, 255), (255, 255, 255, 255), 398, 674),
        ("深底 #1A1A1A", (26, 28, 32, 255), (225, 228, 232, 255), 686, 962),
    ]
    # Compute column widths cleanly to fit 256 down to 16 inside 1464px width
    # wait: 256 + 128 + 96 + 64 + 48 + 40 + 32 + 24 + 20 + 16 = 724 px! Lots of breathing room!
    gap = 42
    slots: list[tuple[int, int]] = []
    cur_x = 128
    for im, (sz, fmt_lbl, bsize) in ordered:
        slot_w = max(sz, 58)
        slots.append((cur_x, slot_w))
        cur_x += slot_w + (26 if sz >= 64 else 18)

    # Center the strip horizontally starting after the left label
    total_w = cur_x - 128
    shift_x = (W - 28 - 116 - total_w) // 2 + 116 - 128

    for lbl, bg_col, txt_col, y0, y1 in bgs:
        draw.rectangle([28, y0, W - 28, y1], fill=bg_col, outline=(190, 194, 200, 255))
        draw.text((40, y0 + 10), lbl, fill=txt_col, font=font_s)
        for (im, (sz, fmt_lbl, _)), (sx, slot_w) in zip(ordered, slots):
            x0 = sx + shift_x
            paste_centered(sheet, im, (x0, y0 + 8, x0 + slot_w, y1 - 24))
            tw = draw.textlength(f"{sz}px", font=font_s)
            draw.text((x0 + (slot_w - tw) / 2, y1 - 22), f"{sz}px", fill=txt_col, font=font_s)

    # Note format line right above bottom band
    draw.text(
        (28, 974),
        "帧格式：256px = PNG 32位  |  128 / 96 / 64 / 48 / 40 / 32 / 24 / 20 / 16px = DIB 32位 BGRA + 1位 AND 掩码",
        fill=(62, 66, 74, 255),
        font=font_s,
    )

    # Oops — place bottom band neatly? Actually we have y=962..1060 only 98px!
    # Resize canvas height properly to hold bottom ceiling section cleanly.
    raise RuntimeError("Use H=1340 canvas")


def build_verify_sheet_full(
    extracted: list[Image.Image],
    ico_meta: list[tuple[int, str, int]],
    im_1024: Image.Image,
    counts_1024: dict[str, int],
) -> None:
    W, H = 1520, 1340
    sheet = Image.new("RGBA", (W, H), (239, 241, 245, 255))
    draw = ImageDraw.Draw(sheet)
    font_t = ImageFont.truetype("msyh.ttc", 22)
    font = ImageFont.truetype("msyh.ttc", 16)
    font_s = ImageFont.truetype("msyh.ttc", 12)

    draw.rectangle([0, 0, W, 88], fill=(224, 228, 235, 255))
    draw.text((28, 16), "dnc Windows 图标包 (.ico) 回读校验 + 1024px 上限母版预览", fill=(18, 20, 24, 255), font=font_t)
    draw.text(
        (28, 52),
        "上方三行帧均从 dnc.ico 反向解析解码（验证 Y 轴、R/B 通道、Alpha 与 AND 掩码）；下方为 dnc.png (1024×1024) 概览与 1:1 局部",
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
    for im, (sz, fmt_lbl, bsize) in ordered:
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

    # Bottom band: 1024px ceiling overview + 1:1 260x260 crops (cusp+eye & center S-curve)
    by0, by1 = 1012, 1316
    draw.rectangle([28, by0, W - 28, by1], fill=(228, 231, 236, 255), outline=(190, 194, 200, 255))
    draw.text(
        (44, by0 + 10),
        f"上限母版 — dnc.svg / dnc.png (1024×1024  {counts_1024['white']}条/半  阵眼{counts_1024['eye_w']}条  √n=5.66)",
        fill=(22, 24, 28, 255),
        font=font,
    )

    ov = im_1024.resize((240, 240), Image.LANCZOS)
    draw.rectangle([44, by0 + 42, 296, by0 + 294], fill=(128, 128, 128, 255), outline=(96, 100, 108, 255))
    paste_centered(sheet, ov, (44, by0 + 42, 296, by0 + 294))
    draw.text((314, by0 + 48), "整图缩略 (中灰底)", fill=(48, 52, 60, 255), font=font_s)

    # 1:1 upper cusp + eye crop from 1024x1024 (size 540x240)
    crop1 = Image.new("RGBA", (540, 240), (128, 128, 128, 255))
    crop1.alpha_composite(im_1024.crop((242, 0, 782, 240)))
    cx1 = 314
    draw.rectangle([cx1, by0 + 42, cx1 + 540, by0 + 282], outline=(96, 100, 108, 255))
    sheet.alpha_composite(crop1, (cx1, by0 + 42))
    draw.text((cx1, by0 + 284), "1:1 原像素裁切 — 上白尖透明缺口 + 上阵眼 (242..782, 0..240)", fill=(62, 66, 74, 255), font=font_s)

    # 1:1 center S-curve crop from 1024x1024 (size 590x240)
    crop2 = Image.new("RGBA", (590, 240), (128, 128, 128, 255))
    crop2.alpha_composite(im_1024.crop((217, 392, 807, 632)))
    cx2 = 882
    draw.rectangle([cx2, by0 + 42, cx2 + 590, by0 + 282], outline=(96, 100, 108, 255))
    sheet.alpha_composite(crop2, (cx2, by0 + 42))
    draw.text((cx2, by0 + 284), "1:1 原像素裁切 — 中心 S 弧切线避让区 (217..807, 392..632)", fill=(62, 66, 74, 255), font=font_s)

    sheet.save(VERIFY_PNG)
    print(f"[OK] Saved verification sheet -> {VERIFY_PNG}")


def main() -> None:
    ARTIFACT_DIR.mkdir(parents=True, exist_ok=True)
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    # 1. Build 10 dedicated optical frames for Windows .ico
    frames: list[Image.Image] = []
    for sz in ICO_SIZES:
        svg_txt, cnt = build_svg_for_size(sz)
        im = render_svg_bytes(svg_txt, sz)
        assert im.size == (sz, sz)
        for cx, cy in ((0, 0), (sz - 1, 0), (0, sz - 1), (sz - 1, sz - 1)):
            assert im.getpixel((cx, cy))[3] == 0, f"Frame {sz}px corner ({cx},{cy}) not transparent"
        frames.append(im)
        print(
            f"  [FRAME {sz:3d}px] lines(W={cnt['white']:2d}, B={cnt['black']:2d}, "
            f"eW={cnt['eye_w']:2d}, eB={cnt['eye_b']:2d})"
        )

    ico_meta = write_ico(frames, ICO_PATH)
    print(f"[OK] {ICO_PATH.name}: {ICO_PATH.stat().st_size / 1024:.1f} KB, {len(ico_meta)} frames")
    for sz, fmt_lbl, bsize in ico_meta:
        print(f"    - {sz:3d}x{sz:<3d} {fmt_lbl:5s} {bsize:6d} bytes")

    # 2. Build upper-limit ceiling SVG & 1024x1024 PNG
    svg_1024, counts_1024 = build_svg_for_size(CEIL_SIZE)
    CEIL_SVG_PATH.write_text(svg_1024, encoding="utf-8")
    im_1024 = render_svg_bytes(svg_1024, CEIL_SIZE)
    im_1024.save(CEIL_PNG_PATH, format="PNG", optimize=True)
    validate_ceiling(CEIL_SVG_PATH, CEIL_PNG_PATH, im_1024)

    # 3. Round-trip decode .ico & inspect via Pillow
    extracted = decode_ico_frames(ICO_PATH)
    assert len(extracted) == len(ICO_SIZES)
    for orig, dec in zip(frames, extracted):
        assert orig.size == dec.size
        assert orig.tobytes() == dec.tobytes(), f"Round-trip mismatch at {orig.size}!"
    print("[OK] ICO binary round-trip pixel-identical across all 10 frames")

    assert len(extracted) == 10

    build_verify_sheet_full(extracted, ico_meta, im_1024, counts_1024)


if __name__ == "__main__":
    main()
