"""Pre-launch seat assignment. Use on a trusted tailnet with matching game builds."""
import base64
import getpass
import ipaddress
import os
import secrets
import socket
import subprocess
import sys
import tempfile
from contextlib import ExitStack

PORT = 43759

def peer(value):
    ip = ipaddress.IPv4Address(value)
    if ip not in ipaddress.ip_network("100.64.0.0/10"):
        raise ValueError("Expected a Tailscale IPv4 address")
    return ip

def config(ips, seat, key):
    return dict(BOM_PEERS=",".join(map(str, ips)), BOM_ROOM=key.hex(),
                SH_SLOT=str(seat), RECOMP_ONLINE="0")

def receive(sock, size):
    data = bytearray()
    while len(data) < size:
        part = sock.recv(size - len(data))
        if not part:
            raise ConnectionError("Room closed before all players joined")
        data.extend(part)
    return bytes(data)

def host(local, count, show=print):
    if not 2 <= count <= 4:
        raise ValueError("Choose 2, 3 or 4 players including the host")
    local = peer(local)
    key = secrets.token_bytes(16)
    ips = [local]
    clients = []
    with ExitStack() as stack:
        server = stack.enter_context(socket.socket())
        server.bind((str(local), PORT))
        server.listen(4)
        server.settimeout(180)
        show(base64.urlsafe_b64encode(local.packed + key).decode().rstrip("="))
        while len(ips) < count:
            client, addr = server.accept()
            try:
                client.settimeout(4)
                remote = peer(addr[0])
                if not secrets.compare_digest(receive(client, 16), key):
                    raise ValueError("Incorrect invite")
            except (OSError, ValueError):
                client.close()
                continue
            clients.append(stack.enter_context(client))
            ips.append(remote)
        roster = b"".join(ip.packed for ip in ips)
        for seat, client in enumerate(clients, 1):
            client.sendall(bytes([seat, count]) + roster)
    return config(ips, 0, key)

def join(local, code):
    local = peer(local)
    if len(code) != 27:
        raise ValueError("Expected a 27-character room code")
    data = base64.b64decode(code + "=", altchars=b"-_", validate=True)
    target = peer(data[:4])
    with socket.socket() as client:
        client.bind((str(local), 0))
        client.settimeout(10)
        client.connect((str(target), PORT))
        client.sendall(data[4:])
        client.settimeout(190)
        seat, count = receive(client, 2)
        if not 1 <= seat < count <= 4:
            raise ValueError("Invalid seat assignment")
        ips = [peer(receive(client, 4)) for _ in range(count)]
        if ips[0] != target or ips[seat] != local:
            raise ValueError("Unexpected room addresses")
        return config(ips, seat, data[4:])

from pathlib import Path
import struct

def load_assets(app, out, archive, names):
    """Stage only requested local assets from the game's POD5 index."""
    pod = next(p for p in app.iterdir() if p.name.lower() == archive)
    with pod.open("rb") as f:
        header = f.read(276)
        if header[:4] != b"POD5":
            raise ValueError("Expected a POD5 archive")
        count, = struct.unpack_from("<I", header, 88)
        table, _, length = struct.unpack_from("<III", header, 264)
        if count > 100000 or length > 16000000 or table + count * 32 + length > pod.stat().st_size:
            raise ValueError("Invalid archive directory")
        f.seek(table)
        entries = f.read(count * 32)
        paths = f.read(length)
        for name, size, offset, unpacked, *_ in struct.iter_unpack("<8I", entries):
            if name >= length:
                continue
            key = paths[name: name + 256].split(b"\0", 1)[0].lower().replace(b"\\", b"/")
            if key not in names or size != unpacked or size > 4194304:
                continue
            path = out / names[key]
            if path.exists():
                continue
            f.seek(offset)
            data = f.read(size)
            if len(data) != size:
                raise ValueError("Incomplete asset")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)

def stage(app, out):
    load_assets(app, out, "pp2general.pod", {b"art/fx/dfx_spark.tex": "dfx_spark.tex"})
    load_assets(app, out, "pp2world_fire.pod", {b"sets/world_fire.bst": "world_Fire.bst"})

if __name__ == "__main__":
    local = subprocess.check_output(["tailscale", "ip", "-4"], text=True).strip()
    if sys.argv[1:2] == ["host"] and len(sys.argv) >= 4:
        env = host(local, int(sys.argv[2]), lambda code: print("Private invite", code, flush=True))
        cmd = sys.argv[3:]
    elif sys.argv[1:2] == ["join"] and len(sys.argv) >= 3:
        env = join(local, getpass.getpass("Paste private invite > ").strip())
        cmd = sys.argv[2:]
    else:
        raise SystemExit("host PLAYER_COUNT GAME_EXE [ARGS ...] or join GAME_EXE [ARGS ...]")
    print("Choose Host Ad Hoc Game" if env["SH_SLOT"] == "0" else "Choose Join Ad Hoc Game", flush=True)
    with tempfile.TemporaryDirectory(prefix="bom-room-") as directory:
        stage(Path(os.environ.get("RECOMP_FS", "fs")) / "app0", Path(directory))
        env["BOM_ROOM_FILES"] = directory
        raise SystemExit(subprocess.call(cmd, env={**os.environ, **env}))
