"""Opt-in end-to-end check of the launcher API on loopback only."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import secrets
import socket
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher.client import Profile, Unavailable


def pair(store, modes, expected):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as a, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as b:
        for s in a, b:
            s.bind(("127.0.0.1", 0))
        ports = (a.getsockname()[1], b.getsockname()[1])
    key = secrets.token_hex(32)
    def endpoint(index):
        try:
            return Profile(modes[index], store).connect(ports[index], "127.0.0.1:"+str(ports[1-index]), index, key)
        except Unavailable as exc:
            if expected or key in str(exc):
                raise
            return None
    with ThreadPoolExecutor(max_workers=2) as workers:
        outcomes = list(workers.map(endpoint, (0, 1)))
    if [bool(v) for v in outcomes] != [expected, expected]:
        raise RuntimeError("Peers did not independently agree on the profile")
    if any(key in v for v in outcomes if v):
        raise RuntimeError("Private invitation exposed in results")
    print("PASS", "/".join(modes), "acknowledged" if expected else "refused", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        pair(Path(tmp), ("legacy","legacy"), True)
        pair(Path(tmp), ("vanilla","vanilla"), True)
        pair(Path(tmp), ("vanilla","legacy"), False)
        if list(Path(tmp).iterdir()):
            raise RuntimeError("Connection created persistent data")
