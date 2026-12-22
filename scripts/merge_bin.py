# PlatformIO post-build: writes web/<name>-factory.bin (flash at 0x0) and web/<name>-ota.bin,
# where <name> is the environment's custom_fw_name.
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
    name = env.GetProjectOption("custom_fw_name", env.subst("$PIOENV"))
    out = os.path.join(dist, name + "-factory.bin")
    subprocess.check_call([esptool, "--chip", "esp32c6", "merge-bin", "-o", out,
                           "--flash-mode", "dio", "--flash-size", "4MB",
                           "0x0", os.path.join(build, "bootloader.bin"),
                           "0x8000", os.path.join(build, "partitions.bin"),
                           "0xe000", boot_app0,
                           "0x10000", os.path.join(build, "firmware.bin")])
    if "huge_app" not in env.GetProjectOption("board_build.partitions", ""):  # only builds with two app slots
        shutil.copy(os.path.join(build, "firmware.bin"), os.path.join(dist, name + "-ota.bin"))
    print("Wrote", out)

env.AddPostAction("$BUILD_DIR/firmware.bin", merge)
