#!/usr/bin/env python3
"""Runs the module on EspOS in the ESP32-S3 emulator, with real courses served from this computer.

From the repository of EspOS, with ESP-IDF active:
    tests/https/make.sh
    tools/build.sh os qemu_s3
    tools/build.sh elf onx2432g028 <Slovingo>/esp32/espos-app/slovingo
Then, <site> being the built site (the folder of courses.json):
    python3 esp32/espos-app/tests/test_emulator.py <EspOS> <site> [<folder for the screenshots>]
"""
import json
import sys
import tempfile
import time
from pathlib import Path

ESPOS, SITE = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
SHOTS = Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
sys.path.insert(0, str(ESPOS / "tests"))

from PIL import Image  # noqa: E402
from test_qemu import BUILD, PASSWORD, check, has  # noqa: E402
from test_s3 import S3Board, Server  # noqa: E402

MODULE = BUILD / "onx2432g028/elf-slovingo/slovingo.app.elf"


def main():
    files = {f"/{path.relative_to(SITE)}": path.read_bytes()
             for path in [SITE / "courses.json", *SITE.glob("*/api/**/*")] if path.is_file()}
    server = Server(files)
    with tempfile.TemporaryDirectory() as workdir:
        b = S3Board(workdir)
        b.make_flash(BUILD / "qemu_s3/os")

        def look(name):
            pixel = b.screen()
            image = Image.new("RGB", (320, 240))
            image.putdata([pixel(x, y) for y in range(240) for x in range(320)])
            if SHOTS:
                SHOTS.mkdir(parents=True, exist_ok=True)
                image.save(SHOTS / f"{name}.png")
            return image

        def touch(*args, wait=1.5):
            b.run("touch " + " ".join(map(str, args)))
            time.sleep(wait)

        def memory(name):
            info = json.loads(b.http("/api/info")[1])
            print(f"     {name}: " + ", ".join(f"{k} {v}" for k, v in info.items() if "ram" in k))
            return info

        def start(wait):
            b.run('keys send "app run /data/bin/slovingo.elf" enter')
            time.sleep(wait)

        try:
            b.start()
            b.boot()
            b.run(f"passwd {PASSWORD}")
            time.sleep(2)
            b.upload(MODULE, "/data/bin/slovingo.elf")
            b.run("mkdir -p /data/slovingo")
            b.run(f"echo site={server.url}/ > /data/slovingo/settings.txt")
            b.run("keys send start ok")             # Home > Terminal
            time.sleep(1.5)
            before = memory("before")

            start(4)
            look("courses")
            check("the list of courses is downloaded", server.requests, has("/courses.json"))
            touch(160, 55, wait=5)                  # the first course
            course = look("map")
            memory("on the map")
            check("the course and its map", server.requests, has("/sk-fr-kids/api/index.json", "/sk-fr-kids/api/img/map-240.jpg"))
            check("the picture of the map is drawn", len(set(course.crop((190, 0, 320, 240)).get_flattened_data())), lambda n: n > 2000)
            touch(90, 135)                          # Continue
            look("sheets")
            touch(160, 55)                          # the first sheet
            touch(160, 65, wait=6)                  # Read
            first = look("page")
            memory("on a page with an image")
            touch(296, 220)
            check("the arrow turns the page", first.tobytes() != look("page-2").tobytes(), True)
            touch(60, 100, 260, 100, wait=2)
            check("a swipe turns it back", first.tobytes() == look("page-1").tobytes(), True)
            touch(26, 220)
            touch(296, 220)                         # the next sheet
            touch(160, 103, wait=4)                 # Exercises
            look("exercise")
            check("the exercises are downloaded", server.requests, has("/sk-fr-kids/api/exercises/introduction-le-pays.json"))
            touch(26, 220)
            touch(26, 220)
            touch(26, 220)
            touch(26, 220, wait=3)                  # out
            check("the app ends", b.run("ls /data/slovingo"), has("courses.json", "sk-fr-kids"))
            requests = len(server.requests)

            server.shutdown()                       # without the site, from the copies
            server.server_close()
            start(6)
            check("the course opens without the network", look("offline").tobytes() == course.tobytes(), True)
            check("nothing came from the site", len(server.requests), requests)
            touch(26, 220, wait=3)
            time.sleep(6)                           # the last connection ends
            middle = memory("after")
            for _ in range(3):
                start(4)
                touch(26, 220, wait=3)
            after = memory("after 3 other runs")
            check("the memory is given back", middle["ram_free"] - after["ram_free"], lambda lost: lost < 500)
        finally:
            b.stop()
            Path("/tmp/slovingo.log").write_text(b.log)
    print(f"\n{check.failed} failed" if check.failed else "\nAll passed")
    sys.exit(check.failed > 0)


if __name__ == "__main__":
    main()
