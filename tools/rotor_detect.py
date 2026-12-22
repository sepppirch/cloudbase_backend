"""Detect lee rotors in the FluidX3D wind stacks.

Input: one wind stack per tile and direction, as written by FluidX3D setup.cpp:
    <tile>/<dir>/<z>.bmp   (dir = owind, wwind, nwind, swind; 212x212 px, one BMP per z cell)
    pixel R,G,B = velocity x,y,z encoded as  c = int(v * 254 + 127)  in LBM units,
    inflow speed lbm_u = 0.15, solid (terrain) cells are exactly (127,127,127).

Output, all in one new folder WindTurbulence (next to the tile folders, or --out):
    WindTurbulence/<tile>/<dir>/<z>.png   RGBA: RGB = unchanged copy of the wind pixel,
                                          A = rotor score 0..255 (0 = no rotor)
    WindTurbulence/<tile>/<dir>_preview.png  strongest score in each column, over a terrain shade

A rotor is seeded where the flow runs against the main wind (reversed flow) while rotating
about a horizontal axis across the wind (spanwise vorticity), like a lee rotor. Seed blobs
smaller than MIN_CLUSTER cells are dropped. Around the kept seeds, vortex cores (normalised
Q-criterion > 0) with the same spanwise rotation are added at a lower score.

Usage:
    python tools/rotor_detect.py E:/cb_geodata/13_-34         # -> E:/cb_geodata/WindTurbulence/13_-34/...
    python tools/rotor_detect.py E:/cb_geodata/13_-34 --dirs owind --out C:/tmp/WindTurbulence
    python tools/rotor_detect.py E:/cb_geodata --all --jobs 8  # every tile -> E:/cb_geodata/WindTurbulence/...
"""

import argparse
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image
from scipy import ndimage

LBM_U = 0.15            # inflow speed in LBM units (setup.cpp lbm_u)
SOLID = 127             # encoded value of zero velocity
TILE_M = 2021.68        # tile edge in metres (setup.cpp: 202168 UE units over 212 cells)
DIRS = ("owind", "wwind", "nwind", "swind")

# Score tuning (velocities relative to the inflow speed, so independent of the wind strength)
REVERSED_FULL = 0.25    # reversed flow of 25 % of the inflow speed = full "reversed" score
QN_START, QN_FULL = 0.1, 0.5
SPAN_FULL = 0.15        # spanwise vorticity * dx / U_inflow giving full "rotation" score
MIN_CLUSTER = 200       # cells (~10 m each); smaller reversed-flow blobs are dropped as noise
SCORE_CLUSTER = 0.25    # seed cells above this form the clusters
GROW = 4                # cells around a kept seed in which vortex cores are added
CORE_WEIGHT = 0.6       # score of a vortex core that is not itself reversed flow
EDGE = 4                # cells at the domain sides are ignored (inflow/outflow boundaries)


def load_stack(folder):
    """Returns (z0, raw[z,row,col,3] uint8 as read, vel[z,row,col,3] relative to inflow, solid[z,row,col])."""
    zs = sorted(int(f[:-4]) for f in os.listdir(folder) if f.endswith(".bmp") and f[:-4].isdigit())
    if not zs:
        return None
    if zs != list(range(zs[0], zs[-1] + 1)):
        raise ValueError(f"{folder}: z slices are not contiguous")
    raw = np.stack([np.asarray(Image.open(os.path.join(folder, f"{z}.bmp")).convert("RGB")) for z in zs])
    solid = (raw == SOLID).all(-1)
    vel = (raw.astype(np.float32) - SOLID) / 254.0 / LBM_U
    vel[solid] = 0.0
    return zs[0], raw, vel, solid


def rotor_score(vel, solid):
    # Array axes are (z, row, col). From setup.cpp: row = LBM x (R channel), col = LBM y (G), z = LBM z (B).
    # Smooth a little first: 8-bit values are coarse steps and gradients of them are noisy.
    v = np.stack([ndimage.gaussian_filter(vel[..., c], 1.0) for c in range(3)], -1)
    u, w_, wz = v[..., 0], v[..., 1], v[..., 2]  # components along row, col, z

    # Main wind: mean horizontal flow of the top slices (well above the terrain)
    top = vel[-4:][~solid[-4:]]
    main = top[:, :2].mean(0)
    main = main / max(np.linalg.norm(main), 1e-6)
    span_axis = np.array([-main[1], main[0]])  # horizontal, across the wind

    # Velocity gradients, per cell (dx = 1): J[i][j] = d v_i / d x_j, with x = (row, col, z)
    def grads(f):
        dz, dr, dc = np.gradient(f)
        return dr, dc, dz

    J = np.empty(v.shape[:3] + (3, 3), np.float32)
    for i, comp in enumerate((u, w_, wz)):
        J[..., i, 0], J[..., i, 1], J[..., i, 2] = grads(comp)
    S = 0.5 * (J + np.swapaxes(J, -1, -2))
    O = 0.5 * (J - np.swapaxes(J, -1, -2))
    s2 = (S * S).sum((-1, -2))
    o2 = (O * O).sum((-1, -2))
    qn = (o2 - s2) / (o2 + s2 + 1e-6)

    # Vorticity (curl) and its horizontal component across the wind
    om_r = J[..., 2, 1] - J[..., 1, 2]
    om_c = J[..., 0, 2] - J[..., 2, 0]
    span = np.abs(om_r * span_axis[0] + om_c * span_axis[1])   # = |omega_span| * dx / U_inflow

    u_par = u * main[0] + w_ * main[1]
    reversed_ = np.clip(-u_par / REVERSED_FULL, 0, 1)
    core = np.clip((qn - QN_START) / (QN_FULL - QN_START), 0, 1)
    rot = np.clip(span / SPAN_FULL, 0, 1)

    # Ignore terrain, the cell layer touching it (wall artefacts) and the domain sides
    valid = ~ndimage.binary_dilation(solid, iterations=1)
    valid[:, :EDGE, :] = valid[:, -EDGE:, :] = False
    valid[:, :, :EDGE] = valid[:, :, -EDGE:] = False

    # A rotor needs reversed flow with spanwise rotation: that seeds it.
    seed = reversed_ * rot * valid
    labels, n = ndimage.label(seed > SCORE_CLUSTER)
    if not n:
        return np.zeros_like(seed), main, 0, 0
    sizes = ndimage.sum(np.ones_like(seed), labels, index=np.arange(1, n + 1))
    keep = np.zeros(n + 1, bool)
    keep[1:] = sizes >= MIN_CLUSTER
    # Vortex cores turning the same way count as part of the rotor only next to a kept seed
    near = ndimage.binary_dilation(keep[labels], iterations=GROW)
    score = np.maximum(seed, CORE_WEIGHT * core * rot) * near * valid
    return score.astype(np.float32), main, int(keep.sum()), int(sizes.max())


def write_outputs(out_dir, preview_path, z0, raw, score, solid):
    os.makedirs(out_dir, exist_ok=True)
    alpha = np.round(score * 255).astype(np.uint8)
    for i in range(score.shape[0]):
        rgba = np.dstack([raw[i], alpha[i]])  # wind pixels untouched, rotor score as alpha
        Image.fromarray(rgba, "RGBA").save(os.path.join(out_dir, f"{z0 + i}.png"))
    # Preview: terrain height shade + strongest rotor score in each column (red)
    ground = solid.sum(0).astype(np.float32)
    shade = (40 + 160 * ground / max(ground.max(), 1)).astype(np.uint8)
    top = score.max(0)
    rgb = np.stack([shade] * 3, -1).astype(np.float32)
    rgb[..., 0] = rgb[..., 0] * (1 - top) + 255 * top
    rgb[..., 1] *= 1 - top
    rgb[..., 2] *= 1 - top
    Image.fromarray(rgb.astype(np.uint8)).resize((424, 424), Image.NEAREST).save(preview_path)


def process(tile, dirs, out_root):
    name = os.path.basename(os.path.normpath(tile))
    lines = []
    for d in dirs:
        src = os.path.join(tile, d)
        if not os.path.isdir(src):
            continue
        loaded = load_stack(src)
        if loaded is None:
            continue
        z0, raw, vel, solid = loaded
        score, main, n, biggest = rotor_score(vel, solid)
        out_tile = os.path.join(out_root, name)
        write_outputs(os.path.join(out_tile, d), os.path.join(out_tile, d + "_preview.png"), z0, raw, score, solid)
        dx = TILE_M / vel.shape[1]
        vol = float((score > 0.5).sum()) * dx ** 3 / 1e9
        lines.append(f"{name} {d}: wind dir (row,col)=({main[0]:+.2f},{main[1]:+.2f}) "
                     f"rotors={n} biggest={biggest} cells, strong volume={vol:.3f} km3, max score={score.max():.2f}")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("path", help="tile folder (contains owind/...), or with --all the folder of all tiles")
    ap.add_argument("--dirs", default=",".join(DIRS), help="comma separated wind folders (default: all four)")
    ap.add_argument("--out", help="output folder (default: WindTurbulence next to the tile folders)")
    ap.add_argument("--all", action="store_true", help="process every tile folder below path")
    ap.add_argument("--jobs", type=int, default=os.cpu_count(), help="parallel processes with --all")
    a = ap.parse_args()
    dirs = [d.strip() for d in a.dirs.split(",") if d.strip()]

    root = os.path.normpath(a.path) if a.all else os.path.dirname(os.path.normpath(a.path))
    out_root = a.out or os.path.join(root, "WindTurbulence")

    if not a.all:
        print(process(a.path, dirs, out_root))
        return
    tiles = sorted(os.path.join(a.path, t) for t in os.listdir(a.path)
                   if t != "WindTurbulence" and any(os.path.isdir(os.path.join(a.path, t, d)) for d in dirs))
    print(f"{len(tiles)} tiles")
    with ProcessPoolExecutor(a.jobs) as ex:
        for i, msg in enumerate(ex.map(process, tiles, [dirs] * len(tiles), [out_root] * len(tiles), chunksize=4)):
            if msg:
                print(f"[{i + 1}/{len(tiles)}] {msg}", flush=True)


if __name__ == "__main__":
    sys.exit(main())
