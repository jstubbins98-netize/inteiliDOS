#!/usr/bin/env python3
"""Verify CHIP CHOMP: host rule tests, then the real game inside the booted OS.

Usage: python3 tests/run_chomp_test.py [kernel.elf] [--screenshot out.ppm]
"""
from pathlib import Path
import argparse
import os
import re
import shutil
import subprocess
import tempfile
import time
from build_test_kernel import build
from run_launchpad_dos_test import Guest

ROOT = Path(__file__).resolve().parents[1]


def host_rules(folder):
    exe = folder/"chomp-rules"
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-g",
                    str(ROOT/"tests/chomp_game_test.c"),
                    str(ROOT/"chomp_easter_egg/chomp_game.c"), "-o", str(exe)], check=True)
    # LeakSanitizer can fail under tracing; keep address/UB checks.
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
    subprocess.run([str(exe)], check=True, env=env)


def cells(guest, folder):
    file = folder/"cells.bin"
    guest.command("pmemsave", {"val": 0xB8000, "size": 4000, "filename": str(file)})
    return file.read_bytes()


def quiet(guest):
    report = guest.command("human-monitor-command", {"command-line": "i /b 0x61"})
    value = int(re.search(r"=\s*0x([0-9a-fA-F]+)", report).group(1), 16)
    assert not value & 3, "PC speaker left on"


def score(guest):
    line = guest.screen().splitlines()[5]
    return int(line[60:].split()[0])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kernel", nargs="?")
    parser.add_argument("--screenshot", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="chomp-test-") as name:
        folder = Path(name)
        host_rules(folder)
        kernel = Path(args.kernel).resolve() if args.kernel else build(folder/"os")
        disc = folder/"disc"; disc.mkdir(); (disc/"TEST.TXT").write_text("CHOMP")
        iso = folder/"disc.iso"
        subprocess.run(["xorriso", "-as", "mkisofs", "-o", str(iso), str(disc)], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        guest = Guest(kernel, iso, False, folder)
        try:
            guest.wait("Welcome to inteiliDOS"); guest.wait("> ")
            guest.text("glados\n"); guest.wait("'GLADOS' is not recognized")
            guest.text("chomp\n")
            screen = guest.wait("READY!")
            assert "C H I P   C H O M P" in screen and "PLAYER ONE" in screen
            assert "BIT ROT" in screen and "PACKET LOSS" in screen and "Esc: quit" in screen
            raw = cells(guest, folder)
            walls = sum(1 for i in range(0, 4000, 2) if raw[i] == 0xDB and raw[i+1] == 0x02)
            assert walls > 400, f"Maze walls missing ({walls})"
            print("PASS: GLADOS removed; CHOMP draws maze, panel and READY", flush=True)

            deadline = time.monotonic()+20
            while "READY!" in guest.screen():
                assert time.monotonic() < deadline, "Game never started"
                time.sleep(.1)
            deadline = time.monotonic()+20
            while score(guest) < 30:
                assert time.monotonic() < deadline, "Chip is not eating bits"
                time.sleep(.2)
            guest.key("down"); guest.key("left")
            time.sleep(1)
            print(f"PASS: play started; chip eats bits (score {score(guest)})", flush=True)

            guest.key("p"); guest.wait("PAUSED")
            paused = score(guest); time.sleep(1.2)
            assert score(guest) == paused, "Score changed while paused"
            quiet(guest)
            guest.key("p")
            deadline = time.monotonic()+20
            while "PAUSED" in guest.screen():
                assert time.monotonic() < deadline
                time.sleep(.1)
            print("PASS: pause freezes play and silences the speaker", flush=True)

            guest.command("screendump", {"filename": str(folder/"chomp.ppm")})
            if args.screenshot:
                shutil.copyfile(folder/"chomp.ppm", args.screenshot)
            guest.key("esc"); guest.wait("> ")
            time.sleep(.3)
            quiet(guest)
            shell = guest.screen()
            assert "C H I P" not in shell and "BIT ROT" not in shell
            assert "'GLADOS' is not recognized" in shell, "Shell screen was not restored"
            raw = cells(guest, folder)
            assert not any(raw[i] == 0xDB and raw[i+1] == 0x02 for i in range(0, 4000, 2))
            guest.text("echo"); guest.key("spc"); guest.text("restored\n")
            guest.wait("restored")
            print("PASS: Esc restores the shell screen, cursor and silent speaker")
        finally:
            guest.close()


if __name__ == "__main__":
    main()
