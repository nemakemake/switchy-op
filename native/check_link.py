"""Exercise a stalled handshake, mismatched heartbeat and reconnect on loopback."""

import asyncio
import json
import socket
import subprocess

from switchy_op.demo import KEY, ROOT
from switchy_op.gateway import Gateway, load_config
from switchy_op.protocol import PROTO, StreamPacket, encode, hello_mac
from switchy_op.sim import SimRobot


def check_retries() -> None:
    with socket.socket(type=socket.SOCK_DGRAM) as peer:
        peer.bind(("127.0.0.1", 0))
        peer.settimeout(4)
        with subprocess.Popen(["build/link_selftest", str(peer.getsockname()[1]), "7000"]) as probe:
            first, addr = peer.recvfrom(1024)
            assert first.startswith(b"switchy-op/discover/1 ")
            for _ in range(2):
                assert peer.recvfrom(1024) == (first, addr)
            nonce = first.split()[-1].decode()
            reply = {"t": "switchy-op/1", "nonce": nonce, "name": "sim-rover", "port": 7000}
            for _ in range(2):
                peer.sendto(json.dumps(reply).encode(), addr)
            assert probe.wait(timeout=3) == 0
            print("PASS retry after two missing discovery replies")


async def check_gaps() -> None:
    gateway = Gateway(load_config(ROOT / "robots/sim.yaml"), SimRobot(), KEY)
    await gateway.start()
    try:
        probe = await asyncio.create_subprocess_exec(
            "build/link_selftest", str(gateway.udp_port), str(gateway.tcp_port)
        )
        assert await probe.wait() == 0
        reader, writer = await asyncio.open_connection("127.0.0.1", gateway.tcp_port)
        try:
            writer.write(
                encode(
                    {
                        "t": "hello",
                        "proto": PROTO,
                        "session": "local",
                        "nonce": "demo",
                        "mac": hello_mac(KEY, "local", "demo"),
                    }
                )
            )
            assert json.loads(await reader.readline())["t"] == "welcome"
            for seq in (1, 4, 3, 4):
                gateway._on_stream(StreamPacket("local", seq, 0, 0, False, ()))
            writer.write(encode({"t": "ping", "n": 7}))
            async with asyncio.timeout(2):
                while (reply := json.loads(await reader.readline()))["t"] != "pong":
                    pass
            assert reply["n"] == 7 and reply["udp_gaps"] == 2 and reply["udp_live"]
            print("PASS UDP gaps exclude duplicates and ignore late packets")
        finally:
            writer.close()
            await writer.wait_closed()
    finally:
        await gateway.stop()


def main() -> None:
    check_retries()
    asyncio.run(check_gaps())
    with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
        for sock in (tcp, udp):
            sock.bind(("127.0.0.1", 0))
            sock.settimeout(6)
        udp.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 262144)
        tcp.listen()
        welcome = {"t": "welcome", "udp_port": udp.getsockname()[1]}
        with subprocess.Popen(["build/link_selftest", str(tcp.getsockname()[1])]) as process:
            try:
                for attempt in range(3):
                    conn, _ = tcp.accept()
                    with conn, conn.makefile("rb") as reader:
                        conn.settimeout(5)
                        hello = json.loads(reader.readline())
                        if attempt == 0:
                            assert not reader.readline()
                            continue
                        conn.sendall(json.dumps(welcome).encode() + b"\n")
                        if attempt == 1:
                            ping = json.loads(reader.readline())
                            assert ping["t"] == "ping"
                            conn.sendall(b'{"t":"pong","n":-1}\n')
                            assert not reader.readline()
                        packet = json.loads(udp.recv(4096))
                        if attempt == 1:
                            assert packet["dm"]
                            while packet["dm"]:
                                packet = json.loads(udp.recv(4096))
                        assert packet["s"] == hello["session"]
                        assert not packet["dm"] and packet["vx"] == packet["wz"] == 0
                assert process.wait(timeout=3) == 0
                print("PASS stop on heartbeat timeout and neutral first packet on reconnect")
            finally:
                if process.poll() is None:
                    process.kill()


if __name__ == "__main__":
    main()
