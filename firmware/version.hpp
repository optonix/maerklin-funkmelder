#pragma once

// Overridden by tools/firmware_version.py (-DFW_VERSION=...). Local builds
// that skip the script still compile.
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif
