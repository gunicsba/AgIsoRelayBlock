"""Hub + virtual relay block + a VT without a screen and with an AUX-N joystick, all on this computer.

    python pc/end_to_end.py <folder of the programs> <can-tcp-hub.exe> [port]

Two independent runs at the same time, each on a hub and two ports of its own. Takes about half a minute.
"""
import concurrent.futures
import pathlib
import re
import subprocess
import sys
import tempfile
import time

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
programs, hub = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
PORT = int(sys.argv[3]) if len(sys.argv) > 3 else 31100

# See firmware/main/isobus/object_pool_ids.hpp
TITLE, OVERRIDE_BOX, KEY_OVERRIDE, KEY_BUZZER, AUX_BUZZER, WIFI_SSID = 1101, 1940, 1262, 1219, 1560, 1144
relay_fill, di_fill, label = (lambda ch: 1920 + ch), (lambda ch: 1930 + ch), (lambda ch: 1120 + ch)
key_toggle, key_momentary = (lambda ch: 1210 + ch), (lambda ch: 1250 + ch)
aux_toggle, aux_momentary = (lambda ch: 1500 + ch), (lambda ch: 1520 + ch)
VT_LOST, RELAY_FAULT = "00f0ff", "01f0ff"   # SPN 520192 and 520193, FMI 31
FILLED, EMPTY = "2", "0"


class Bench:
    def __init__(self, name, port):
        self.name, self.port, self.results, self.processes = name, port, [], []
        self.folder = pathlib.Path(tempfile.mkdtemp())

    def begin(self):
        self.start("hub", hub, "--listen", f"127.0.0.1:{self.port}", "--ports", "2", "--web", "0", "--no-browser",
                   "--no-isoaglib", "--stats", "0", "--settings", self.folder / "hub.ini")
        time.sleep(1)
        self.start_vt()
        self.ecu = self.start("ecu", programs / "AgIsoRelayBlock", "--interface", f"127.0.0.1:{self.port + 1}")

    def start(self, name, *command):
        output = subprocess.PIPE if name == "vt" else open(self.folder / (name + ".log"), "wb")
        process = subprocess.Popen([str(c) for c in command], cwd=self.folder, stdin=subprocess.PIPE, bufsize=0,
                                   stdout=output, stderr=subprocess.STDOUT)
        self.processes.append(process)
        return process

    def start_vt(self):
        self.vt = self.start("vt", programs / "HeadlessVT", f"127.0.0.1:{self.port}")

    def tell(self, line):
        self.vt.stdin.write((line + "\n").encode())

    def answer(self, begin, strip=None):
        while True:
            line = self.vt.stdout.readline()
            if not line:
                raise RuntimeError("the VT stopped")
            text = line.decode("iso-8859-1").strip(strip)
            if text.startswith(begin):
                return text

    def get(self, object_id):
        self.tell(f"get {object_id}")
        return self.answer(f"{object_id} =").split("=", 1)[1].strip()

    def get_raw(self, object_id):
        """With the spaces the pool reserves."""
        self.tell(f"get {object_id}")
        return self.answer(f"{object_id} =", strip="\r\n").split("= ", 1)[1]

    def dm1(self):
        self.tell("dm1")
        return self.answer("dm1")

    def board(self):
        """The simulated board's own pins, not what the screen shows."""
        self.get(TITLE)   # the VT has done everything asked before
        log = self.folder / "ecu.log"
        size = log.stat().st_size
        self.ecu.stdin.write(b"a\n")
        for _ in range(100):
            found = re.search(rb"relays (\S+)  inputs (\S+)  buzzer (\d+)", log.read_bytes()[size:])
            if found:
                return found[1].decode().replace("-", ""), int(found[3])
            time.sleep(0.02)
        raise RuntimeError("no status from the relay block")

    def relays(self):
        return self.board()[0]

    def ecu_key(self, key):
        self.get(TITLE)
        self.ecu.stdin.write((key + "\n").encode())
        self.tell("wait 400")

    def check(self, what, ok, seen=""):
        print("OK    " if ok else "FAILED", f"[{self.name}] {what}", seen, flush=True)
        self.results.append(bool(ok))

    def connected(self):
        self.tell("connect")
        if "ok" not in self.answer("pool parsed"):
            raise RuntimeError("no object pool in 30 s")
        self.tell("wait 2500")   # the screen is refreshed after the connection


def functions(b):
    b.connected()
    title = b.get(TITLE)
    b.check("pool accepted, version in the title", title.startswith("AgIsoRelayBlock ") and len(title) > 16, title)
    b.check("WiFi panel", b.get(WIFI_SSID).startswith("SSID: AgIsoBlock-DEMO"))
    b.check("the labels have room for the ! mark", all(len(b.get_raw(label(ch))) >= 3 for ch in range(1, 9)))
    b.check("all relays off at start", b.relays() == "")

    b.tell(f"key {key_toggle(1)}")
    b.tell(f"key {key_toggle(8)}")
    b.check("soft keys switch relays", b.relays() == "18" and b.get(relay_fill(1)) == FILLED == b.get(relay_fill(8)), b.relays())
    b.tell(f"key {key_toggle(8)}")
    b.check("and switch them off", b.relays() == "1" and b.get(relay_fill(8)) == EMPTY, b.relays())
    b.tell(f"key {KEY_BUZZER}")
    b.check("buzzer key", b.board()[1] == 1)

    b.tell(f"assign {aux_toggle(2)} 11")
    b.tell(f"assign {aux_momentary(3)} 12")
    b.tell(f"assign {AUX_BUZZER} 13")
    b.tell("aux 11 1")
    b.tell("aux 11 0")
    b.check("AUX-N toggle latches", b.relays() == "12" and b.get(relay_fill(2)) == FILLED, b.relays())
    b.tell("aux 12 1")
    held = b.relays()
    b.tell("wait 1500")   # the joystick repeats its inputs meanwhile
    b.check("AUX-N momentary holds", held == b.relays() == "123", held)
    b.tell("aux 12 0")
    b.check("and restores on release", b.relays() == "12", b.relays())
    b.tell("aux 13 1")
    b.tell("wait 1500")
    b.tell("aux 13 0")
    b.check("AUX-N buzzer beeps once per press", b.board()[1] == 2)

    b.ecu_key("2")
    b.check("an input switches its relay off", b.relays() == "1" and b.get(label(2)).strip() == "R2!" and b.get(di_fill(2)) == FILLED,
            f"{b.relays()} {b.get(label(2))}")
    b.tell("aux 11 1")
    b.tell("aux 11 0")
    b.tell(f"key {key_toggle(2)}")
    b.tell(f"key {key_momentary(2)} 400")
    b.check("and keeps it off", b.relays() == "1", b.relays())
    b.tell(f"key {KEY_OVERRIDE}")
    b.tell(f"assign {aux_momentary(2)} 14")
    b.tell("aux 14 1")
    b.check("Momentary Override Safety lets the momentary function through", b.get(OVERRIDE_BOX) == FILLED and b.relays() == "12", b.relays())
    b.tell("aux 14 0")
    b.tell("aux 11 1")
    b.tell("aux 11 0")
    b.check("but not the toggle", b.relays() == "1", b.relays())
    b.ecu_key("2")
    b.check("released input doesn't switch it back on", b.relays() == "1" and b.get(label(2)).strip() == "R2")

    b.tell(f"unassign {aux_toggle(2)}")
    b.tell("aux 11 1")
    b.tell("aux 11 0")
    b.check("unassigned function does nothing", b.relays() == "1", b.relays())

    b.ecu_key("h")
    b.tell(f"key {key_toggle(5)}")
    b.tell("wait 1500")
    fault = b.dm1()
    b.check("relay expander fault: no change, DM1", b.relays() == "1" and b.get(relay_fill(5)) == EMPTY and RELAY_FAULT in fault, fault)
    b.ecu_key("h")
    b.tell(f"key {key_toggle(5)}")
    b.tell("wait 1200")
    b.dm1()
    b.tell("wait 2500")   # an active fault is sent every second, and nothing when there is none
    quiet = b.dm1()
    b.check("works again, DM1 stopped", b.relays() == "15" and quiet == "dm1 none", quiet)


def reconnect(b):
    b.connected()
    b.tell(f"key {key_toggle(4)}")
    b.ecu_key("6")
    b.check("a relay on, an input active", b.relays() == "4" and b.get(di_fill(6)) == FILLED)
    b.vt.kill()
    b.vt.wait()
    time.sleep(8)
    log = (b.folder / "ecu.log").read_text(encoding="utf-8", errors="replace")
    b.check("notices that the VT is gone", "VT connection: not connected" in log)
    b.start_vt()
    b.connected()
    b.check("relay kept, the new screen shows it", b.relays() == "4" and b.get(relay_fill(4)) == FILLED, b.relays())
    b.check("and the locked channel", b.get(label(6)).strip() == "R6!" and b.get(di_fill(6)) == FILLED)
    lost = b.dm1()
    b.tell("wait 2500")
    quiet = b.dm1()
    b.check("DM1 while the VT was lost, not since", VT_LOST in lost and quiet == "dm1 none", f"{lost}, {quiet}")


def run(scenario, port):
    b = Bench(scenario.__name__, port)
    try:
        b.begin()
        scenario(b)
        return all(b.results) and bool(b.results)
    except (RuntimeError, OSError) as error:
        b.check(str(error), False)
        return False
    finally:
        for process in b.processes[::-1]:
            process.kill()
        if not b.results or not all(b.results):
            log = b.folder / "ecu.log"
            print(f"[{b.name}]", log.read_text(encoding="utf-8", errors="replace")[-4000:] if log.exists() else "not started")


with concurrent.futures.ThreadPoolExecutor(2) as pool:
    passed = list(pool.map(run, (functions, reconnect), (PORT, PORT + 2)))
sys.exit(0 if all(passed) else 1)
