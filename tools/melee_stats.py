"""Read the real character stats and global rules from your own Melee NTSC 1.02 disc image (plain .iso).

    python melee_stats.py "<melee.iso>" stats.json

The output is made from the disc: keep it on your PC, never in the repository or a download.
Field names and offsets: ftCo_DatAttrs in doldecomp/melee, src/melee/ft/types.h.
"""
import json, struct, sys
from contextlib import contextmanager

FILES = {"Bowser": "Kp", "Captain Falcon": "Ca", "Donkey Kong": "Dk", "Dr. Mario": "Dr", "Falco": "Fc", "Fox": "Fx",
         "Ganondorf": "Gn", "Jigglypuff": "Pr", "Kirby": "Kb", "Link": "Lk", "Luigi": "Lg", "Mario": "Mr", "Marth": "Ms",
         "Mewtwo": "Mt", "Mr. Game & Watch": "Gw", "Ness": "Ns", "Peach": "Pe", "Pikachu": "Pk", "Roy": "Fe",
         "Samus": "Ss", "Sheik": "Sk", "Yoshi": "Ys", "Zelda": "Zd"}
FLOATS = {"walk_accel_mul": 0x00, "walk_accel_base": 0x04, "walk_max_vel": 0x08, "ground_friction": 0x18,
          "dash_initial_velocity": 0x1C, "dash_accel_mul": 0x20, "dash_accel_base": 0x24, "dash_max_velocity": 0x28,
          "jump_startup_time": 0x38, "jump_h_initial_velocity": 0x3C, "jump_v_initial_velocity": 0x40,
          "ground_to_air_jump_momentum_multiplier": 0x44, "jump_h_max_velocity": 0x48, "hop_v_initial_velocity": 0x4C,
          "air_jump_v_multiplier": 0x50, "air_jump_h_multiplier": 0x54, "gravity": 0x5C, "terminal_velocity": 0x60,
          "air_drift_stick_mul": 0x64, "aerial_drift_base": 0x68, "air_drift_max": 0x6C, "aerial_friction": 0x70,
          "fast_fall_velocity": 0x74, "standing_turn_frames": 0x84, "weight": 0x88, "normal_landing_lag": 0xE4,
          "landingairn_lag": 0xE8, "landingairf_lag": 0xEC, "landingairb_lag": 0xF0, "landingairhi_lag": 0xF4,
          "landingairlw_lag": 0xF8}
RULES = {"launch_speed_per_knockback": 0x100, "hitstun_per_knockback": 0x154, "launch_speed_decay": 0x204,
         "shield_health": 0x260, "air_dodge_speed": 0x338, "air_dodge_decay": 0x33C, "air_dodge_landing_lag": 0x344}


@contextmanager
def read_disc(iso):
    """first_struct(name) for a whole Melee 1.02 image."""
    with open(iso, "rb") as f:
        yield _reader(f)


def _reader(f):
    if f.read(6) != b"GALE01":
        sys.exit("not a plain Melee .iso (RVZ/CISO: convert it in Dolphin first)")
    f.seek(7)
    if f.read(1) != b"\x02":
        sys.exit("this is not version 1.02")
    f.seek(0x424)
    fst_at, fst_size = struct.unpack(">II", f.read(8))
    f.seek(fst_at)
    fst = f.read(fst_size)
    count = struct.unpack(">I", fst[8:12])[0]
    disc, size = {}, f.seek(0, 2)
    for i in range(1, count):
        a, start, length = struct.unpack(">III", fst[i * 12:i * 12 + 12])
        if a >> 24 == 0:
            s = count * 12 + (a & 0xFFFFFF)
            disc[fst[s:fst.index(b"\0", s)].decode()] = (start, length)
            if start + length > size:                    # also when it is a file that is not read here
                sys.exit("this disc image is cut short: it has %d bytes and needs at least %d. Nothing was written" % (size, start + length))

    def first_struct(name):
        """The first structure the file's first root points at: where it lies on the disc, and its bytes from there on."""
        start, length = disc[name]
        f.seek(start)
        d = f.read(length)
        data, relocs = struct.unpack(">II", d[4:12])
        root = struct.unpack(">I", d[0x20 + data + relocs * 4:][:4])[0]
        at = 0x20 + struct.unpack(">I", d[0x20 + root:][:4])[0]
        return start + at, d[at:]
    return first_struct


def read(d, at):
    return round(struct.unpack(">f", d[at:at + 4])[0], 6)


def rule_sources(iso):
    """The seven shared values with the place each one comes from. A private record: made from the disc."""
    with read_disc(iso) as first_struct:
        start, d = first_struct("PlCo.dat")
    return [{"rule": k, "file": "PlCo.dat", "offset_in_structure": "0x%X" % at, "offset_on_disc": "0x%X" % (start + at),
             "bytes": d[at:at + 4].hex(), "value": read(d, at)} for k, at in RULES.items()]


def main(iso, out):
    fighters = {}
    with read_disc(iso) as first_struct:
        for who, code in FILES.items():
            d = first_struct("Pl%s.dat" % code)[1]
            fighters[who] = {k: read(d, at) for k, at in FLOATS.items()}
            fighters[who]["max_jumps"] = struct.unpack(">i", d[0x58:0x5C])[0]
        rules = first_struct("PlCo.dat")[1]
    fox = fighters["Fox"]
    if (fox["dash_max_velocity"], fox["gravity"], fox["weight"]) != (2.2, 0.23, 75.0):
        print("Fox check: FAILED, nothing was written")          # wrong numbers must never reach a file
        return 1
    with open(out, "w") as o:
        json.dump({"rules": {k: read(rules, at) for k, at in RULES.items()}, "fighters": fighters}, o, indent=1)
    print("wrote %d fighters to %s; Fox check: OK" % (len(fighters), out))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(*sys.argv[1:]) if len(sys.argv) == 3 else __doc__)
    except (struct.error, ValueError, LookupError, MemoryError) as e:
        sys.exit("this disc image is damaged or cut short (%s). Nothing was written" % e)
    except OSError as e:
        sys.exit(str(e))
