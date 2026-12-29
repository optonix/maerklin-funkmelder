# PlatformIO pre-script. Release CI sets FW_VERSION to the git tag.
Import("env")

import os

def read_version_file(project_dir):
    path = os.path.join(project_dir, "VERSION")
    try:
        with open(path, "r", encoding="utf-8") as handle:
            return handle.read().strip()
    except OSError:
        return ""


project_dir = env.subst("$PROJECT_DIR")
version = os.environ.get("FW_VERSION", "").strip() or read_version_file(project_dir) or "dev"
if any(ch in version for ch in '"\\ \n\r'):
    raise SystemExit("FW_VERSION must be a single token without quotes: %r" % version)

env.Append(CPPDEFINES=[("FW_VERSION", '\\"%s\\"' % version)])
print("FW_VERSION = %s" % version)
