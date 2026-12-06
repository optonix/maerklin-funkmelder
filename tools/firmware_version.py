# PlatformIO pre-script. Release CI sets FW_VERSION to the git tag.
Import("env")

import os

version = os.environ.get("FW_VERSION", "dev").strip() or "dev"
if any(ch in version for ch in '"\\ \n\r'):
    raise SystemExit("FW_VERSION must be a single token without quotes: %r" % version)

env.Append(CPPDEFINES=[("FW_VERSION", '\\"%s\\"' % version)])
print("FW_VERSION = %s" % version)
