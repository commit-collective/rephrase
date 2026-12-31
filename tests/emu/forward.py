"""Passes connections on to a port of this machine's own address, for a client outside it.

    python3 forward.py PORT

Windows reaches a port of WSL through a relay that can keep a connection open after the program behind it has gone,
and then takes no new one. This runs inside WSL instead and closes one side when the other closes. It prints the
address and the port to connect to, and ends with its standard input.
"""
import socket
import sys
import threading
import time


def own_address():
    """The address WSL has on its network with Windows. Nothing is sent."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect(("192.0.2.1", 9))
        return s.getsockname()[0]


def pump(src, dst):
    try:
        while data := src.recv(1 << 16):
            dst.sendall(data)
    except OSError:
        pass
    for s in (src, dst):
        try:
            s.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass


def serve(client, port):
    with client:
        try:
            app = socket.create_connection(("127.0.0.1", port), timeout=2)
        except OSError:
            time.sleep(0.3)  # no app yet: the client connects again
            return
        with app:
            app.settimeout(None)
            for s in (client, app):
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            back = threading.Thread(target=pump, args=(app, client), daemon=True)
            back.start()
            pump(client, app)
            back.join()


def main():
    listener = socket.create_server((own_address(), 0))
    print("%s %d" % listener.getsockname(), flush=True)

    def accept():
        while True:
            client = listener.accept()[0]
            threading.Thread(target=serve, args=(client, int(sys.argv[1])), daemon=True).start()

    threading.Thread(target=accept, daemon=True).start()
    sys.stdin.read()


if __name__ == "__main__":
    main()
