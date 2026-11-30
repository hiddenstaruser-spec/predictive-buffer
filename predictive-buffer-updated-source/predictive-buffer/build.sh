#!/usr/bin/env bash
# Build using the locally installed Geode CLI/SDK.
set -euo pipefail
cd "$(dirname "$0")"
command -v geode >/dev/null 2>&1 || { echo "Geode CLI is required to build this mod." >&2; exit 1; }
geode build
