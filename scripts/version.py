# PlatformIO pre-build script: defines FW_VERSION from git, so that the
# firmware reports exactly what was built (sys_fw_version, serial log).
# Gives "v2.1" on a tag, "v2.1-3-g1a2b3c4" after it, "1a2b3c4" without tags,
# with "-dirty" if there are uncommitted changes.
import subprocess

Import("env")  # noqa: F821 (provided by PlatformIO)

try:
    version = subprocess.check_output(
        ["git", "describe", "--tags", "--always", "--dirty"],
        cwd=env.subst("$PROJECT_DIR"), stderr=subprocess.DEVNULL, text=True).strip()
except Exception:
    version = "unknown"

env.Append(CPPDEFINES=[("FW_VERSION", env.StringifyMacro(version))])  # noqa: F821
print("FW_VERSION:", version)
