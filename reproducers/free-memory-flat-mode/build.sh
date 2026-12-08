#!/usr/bin/env bash
# Run the original allocation size on every FLAT tile, without deleting files
# from the caller's working directory.
set -uo pipefail
SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
export PROGRAMS=${PROGRAMS:-orig}
export HIERARCHIES=${HIERARCHIES:-FLAT}
export ADAPTERS=${ADAPTERS:-1}
export SYSMAN_MODES=${SYSMAN_MODES:-legacy}
exec bash "$SCRIPT_DIR/run_all.sh" "$@"
