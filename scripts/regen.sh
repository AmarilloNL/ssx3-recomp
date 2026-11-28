#!/bin/sh
# Regenerate src/recomp/gen from game-dump/xbox-eu/default.xbe (scripts/regen.py).
#   scripts/regen.sh          lift again (after changing recomp_manual.c)
#   scripts/regen.sh --full   also re-run analysis (after changing config/seed_functions.json)
exec py -3 "$(dirname "$0")/regen.py" "$@"
