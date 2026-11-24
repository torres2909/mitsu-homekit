# PlatformIO post-build: writes dist/mitsuhome-factory.bin (flash at 0x0) and dist/mitsuhome-ota.bin
Import("env")
import os, shutil, subprocess

def merge(source, target, env):
    build = env.subst("$BUILD_DIR")
    proj = env.subst("$PROJECT_DIR")
    dist = os.path.join(proj, "web")
    os.makedirs(dist, exist_ok=True)
    boot_app0 = os.path.join(env.PioPlatform().get_package_dir("framework-arduinoespressif32"),
                             "tools", "partitions", "boot_app0.bin")
    esptool = os.path.join(os.path.dirname(env.subst("$PYTHONEXE")), "esptool")
    out = os.path.join(dist, "mitsuhome-factory.bin")
    subprocess.check_call([esptool, "--chip", "esp32c6", "merge-bin", "-o", out,
                           "--flash-mode", "dio", "--flash-size", "4MB",
                           "0x0", os.path.join(build, "bootloader.bin"),
                           "0x8000", os.path.join(build, "partitions.bin"),
                           "0xe000", boot_app0,
                           "0x10000", os.path.join(build, "firmware.bin")])
    shutil.copy(os.path.join(build, "firmware.bin"), os.path.join(dist, "mitsuhome-ota.bin"))
    print("Wrote", out)

env.AddPostAction("$BUILD_DIR/firmware.bin", merge)
