#!/usr/bin/env python3
"""Make HewnHome trial codes.

Plain Python 3, nothing to install.

    python3 tools/trialcodes/hewn_trial.py keygen            # once: makes your signing key
    python3 tools/trialcodes/hewn_trial.py make               # a code that works for 30 days
    python3 tools/trialcodes/hewn_trial.py make --days 14 --note "Sam's Framing"
    python3 tools/trialcodes/hewn_trial.py make --until 2027-03-31
    python3 tools/trialcodes/hewn_trial.py check HH-....      # what a code says

The private key is kept in ~/.hewnhome-trial/signing-key (never in the repository).
Anyone who has it can make codes, so back it up somewhere safe and don't share it.
Every code made is listed in ~/.hewnhome-trial/codes.csv.
"""

import argparse
import csv
import datetime as dt
import hashlib
import os
import re
import secrets
import sys
from pathlib import Path

# ---------------------------------------------------------------- Ed25519 (RFC 8032, section 6)

P = 2**255 - 19
L = 2**252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P
SQRT_M1 = pow(2, (P - 1) // 4, P)


def _sha512(data):
    return hashlib.sha512(data).digest()


def _add(p, q):
    a = (p[1] - p[0]) * (q[1] - q[0]) % P
    b = (p[1] + p[0]) * (q[1] + q[0]) % P
    c = 2 * p[3] * q[3] * D % P
    d = 2 * p[2] * q[2] % P
    e, f, g, h = b - a, d - c, d + c, b + a
    return (e * f % P, g * h % P, f * g % P, e * h % P)


def _mul(s, p):
    q = (0, 1, 1, 0)
    while s > 0:
        if s & 1:
            q = _add(q, p)
        p = _add(p, p)
        s >>= 1
    return q


def _recover_x(y, sign):
    x2 = (y * y - 1) * pow(D * y * y + 1, P - 2, P)
    x = pow(x2, (P + 3) // 8, P)
    if (x * x - x2) % P:
        x = x * SQRT_M1 % P
    if x & 1 != sign:
        x = P - x
    return x


_GY = 4 * pow(5, P - 2, P) % P
_GX = _recover_x(_GY, 0)
G = (_GX, _GY, 1, _GX * _GY % P)


def _compress(p):
    zinv = pow(p[2], P - 2, P)
    x, y = p[0] * zinv % P, p[1] * zinv % P
    return int.to_bytes(y | ((x & 1) << 255), 32, "little")


def _expand(seed):
    h = _sha512(seed)
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    return a, h[32:]


def public_key(seed):
    a, _ = _expand(seed)
    return _compress(_mul(a, G))


def sign(seed, msg):
    a, prefix = _expand(seed)
    pub = _compress(_mul(a, G))
    r = int.from_bytes(_sha512(prefix + msg), "little") % L
    R = _compress(_mul(r, G))
    k = int.from_bytes(_sha512(R + pub + msg), "little") % L
    s = (r + k * a) % L
    return R + int.to_bytes(s, 32, "little")


def verify(pub, msg, sig):
    if len(pub) != 32 or len(sig) != 64:
        return False
    y = int.from_bytes(pub, "little")
    sign_bit, y = y >> 255, y & ((1 << 255) - 1)
    if y >= P:
        return False
    x = _recover_x(y, sign_bit)
    if (x * x - (y * y - 1) * pow(D * y * y + 1, P - 2, P)) % P:
        return False
    A = (x, y, 1, x * y % P)
    s = int.from_bytes(sig[32:], "little")
    if s >= L:
        return False
    k = int.from_bytes(_sha512(sig[:32] + pub + msg), "little") % L
    return _compress(_mul(s, G)) == _compress(_add(_mul(k, A), _decompress(sig[:32])))


def _decompress(b):
    y = int.from_bytes(b, "little")
    sign_bit, y = y >> 255, y & ((1 << 255) - 1)
    x = _recover_x(y, sign_bit)
    return (x, y, 1, x * y % P)


# ---------------------------------------------------------------- codes (must match src/core/trialcode.cpp)

ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
DOMAIN = b"HEWNHOME-TRIAL"
VERSION = 1
EPOCH = dt.date(2024, 1, 1)

ROOT = Path(__file__).resolve().parents[2]
KEY_HEADER = ROOT / "src" / "core" / "trialkey.h"
HOME = Path(os.environ.get("HEWN_TRIAL_HOME", Path.home() / ".hewnhome-trial"))


def b32encode(data):
    out, buf, bits = [], 0, 0
    for byte in data:
        buf = (buf << 8) | byte
        bits += 8
        while bits >= 5:
            out.append(ALPHABET[(buf >> (bits - 5)) & 31])
            bits -= 5
    if bits:
        out.append(ALPHABET[(buf << (5 - bits)) & 31])
    return "".join(out)


def b32decode(text):
    table = {c: i for i, c in enumerate(ALPHABET)}
    table.update({"O": 0, "I": 1, "L": 1})
    out, buf, bits = bytearray(), 0, 0
    for c in text.upper():
        if c in "- \t\r\n":
            continue
        buf = (buf << 5) | table[c]
        bits += 5
        if bits >= 8:
            out.append((buf >> (bits - 8)) & 0xFF)
            bits -= 8
    return bytes(out)


def format_code(data):
    digits = b32encode(data)
    return "HH-" + "-".join(digits[i:i + 6] for i in range(0, len(digits), 6))


def make_code(seed, expires, serial):
    days = (expires - EPOCH).days
    if not 0 <= days < 65536:
        raise SystemExit("That expiry date is out of range.")
    payload = bytes([VERSION]) + days.to_bytes(2, "big") + serial.to_bytes(4, "big")
    return format_code(payload + sign(seed, DOMAIN + payload))


def read_code(text, pub):
    body = re.sub(r"[\s-]", "", text)
    if len(body) == 116 and body.upper().startswith("HH"):
        body = body[2:]
    data = b32decode(body)
    if len(data) != 71 or data[0] != VERSION:
        return None
    if not verify(pub, DOMAIN + data[:7], data[7:]):
        return None
    return EPOCH + dt.timedelta(days=int.from_bytes(data[1:3], "big")), int.from_bytes(data[3:7], "big")


# ---------------------------------------------------------------- commands

def key_path(args):
    return Path(args.key) if args.key else HOME / "signing-key"


def load_seed(args):
    path = key_path(args)
    if not path.exists():
        raise SystemExit(f"No signing key at {path}. Run 'keygen' first, or pass --key.")
    seed = bytes.fromhex(path.read_text().strip())
    if len(seed) != 32:
        raise SystemExit(f"{path} is not a signing key.")
    return seed


def write_public_key(pub):
    lines = []
    for half in (pub[:16], pub[16:]):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in half) + ",")
    block = ("// HEWN_TRIAL_PUBLIC_KEY_BEGIN\n"
             "inline constexpr unsigned char kTrialPublicKey[32] = {\n" + "\n".join(lines) + "\n};\n"
             "// HEWN_TRIAL_PUBLIC_KEY_END")
    text = KEY_HEADER.read_text()
    new = re.sub(r"// HEWN_TRIAL_PUBLIC_KEY_BEGIN.*?// HEWN_TRIAL_PUBLIC_KEY_END", block, text, flags=re.S)
    KEY_HEADER.write_text(new)


def cmd_keygen(args):
    path = key_path(args)
    if path.exists():
        seed = load_seed(args)
        print(f"Using the signing key already at {path}.")
    else:
        path.parent.mkdir(parents=True, exist_ok=True)
        seed = secrets.token_bytes(32)
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "w") as f:
            f.write(seed.hex() + "\n")
        print(f"Made a new signing key: {path}")
        print("Back this file up somewhere safe. Anyone who has it can make codes.")
    write_public_key(public_key(seed))
    print(f"Wrote the public key into {KEY_HEADER.relative_to(ROOT)}. Commit that file and rebuild;")
    print("from then on HewnHome asks for a trial code when it opens.")


def cmd_make(args):
    seed = load_seed(args)
    if args.until:
        expires = dt.date.fromisoformat(args.until)
    else:
        expires = dt.date.today() + dt.timedelta(days=args.days - 1)
    for _ in range(args.count):
        serial = secrets.randbits(32)
        code = make_code(seed, expires, serial)
        print(code)
        if not args.no_log:
            HOME.mkdir(parents=True, exist_ok=True)
            log = HOME / "codes.csv"
            new = not log.exists()
            with log.open("a", newline="") as f:
                w = csv.writer(f)
                if new:
                    w.writerow(["made", "works through", "serial", "note", "code"])
                w.writerow([dt.date.today().isoformat(), expires.isoformat(), f"{serial:08x}", args.note or "", code])
    print(f"Works through {expires:%A %B %d, %Y}.", file=sys.stderr)


def cmd_check(args):
    pub = public_key(load_seed(args))
    result = read_code(" ".join(args.code), pub)
    if not result:
        raise SystemExit("Not a valid code for this key.")
    expires, serial = result
    left = (expires - dt.date.today()).days + 1
    state = f"{left} days left" if left > 0 else "expired"
    print(f"Valid. Works through {expires.isoformat()} ({state}). Serial {serial:08x}.")


def main():
    ap = argparse.ArgumentParser(description="Make HewnHome trial codes.")
    ap.add_argument("--key", help="signing key file (default ~/.hewnhome-trial/signing-key)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("keygen", help="make the signing key and put its public half in the app")
    m = sub.add_parser("make", help="make trial codes")
    m.add_argument("--days", type=int, default=30, help="how many days it works, counting today (default 30)")
    m.add_argument("--until", help="last day it works, YYYY-MM-DD (instead of --days)")
    m.add_argument("--count", type=int, default=1, help="how many codes to make")
    m.add_argument("--note", help="who it's for, saved in codes.csv")
    m.add_argument("--no-log", action="store_true", help="don't record it in codes.csv")
    c = sub.add_parser("check", help="show what a code says")
    c.add_argument("code", nargs="+")
    args = ap.parse_args()
    {"keygen": cmd_keygen, "make": cmd_make, "check": cmd_check}[args.cmd](args)


if __name__ == "__main__":
    main()
