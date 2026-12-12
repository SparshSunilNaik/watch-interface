# PlatformIO pre-build script: add the shared code's include directories as
# absolute paths. ("-I${PROJECT_DIR}/../shared/config" in build_flags is
# resolved relative to PlatformIO's builder directory, not the project.)
# LVGL needs shared/config/lv_conf.h for its own sources, so the paths are
# added to the global environment that every library build inherits.
import os

Import("env")  # noqa: F821  (provided by SCons)

shared = os.path.normpath(os.path.join(env.subst("$PROJECT_DIR"), "..", "shared"))  # noqa: F821
for path in (os.path.join(shared, "config"), shared):
    if not os.path.isdir(path):
        raise SystemExit(f"shared_paths.py: missing directory {path}")
env.Append(CPPPATH=[os.path.join(shared, "config"), shared])  # noqa: F821


# LVGL ships ARM Helium/NEON assembly (draw/sw/blend/{helium,neon}/*.S). It is
# irrelevant on the Xtensa ESP32-S3 and fails to assemble there because LVGL's
# Kconfig shim pulls ESP-IDF C headers into the .S files. Skip those sources.
def _skip_arm_asm(node):
    return None


env.AddBuildMiddleware(_skip_arm_asm, "*lvgl*.S")  # noqa: F821


# Arduino-ESP32 4.x framework libraries include each other's headers (WiFi ->
# Network.h, LittleFS -> FS.h) without declaring the dependency, so PlatformIO's
# library finder does not give them each other's include paths.
_fw = env.PioPlatform().get_package_dir("framework-arduinoespressif32")  # noqa: F821
if _fw:
    env.Append(CPPPATH=[os.path.join(_fw, "libraries", lib, "src") for lib in ("FS", "Network")])  # noqa: F821
