#!/usr/bin/env bash
# Lance les bancs cocotb du dépôt, puis les mutants.
# Usage : ./check.sh                 toutes les suites : mac, rangee, passe, requant, couche, reseau
#         ./check.sh couche          une seule suite
#         WAVES=1 ./check.sh couche  + chronogramme tb/dump.vcd
set -e
cd "$(dirname "$0")"
if [ -f ../.venv/bin/activate ]; then
    source ../.venv/bin/activate
fi
export PYTHONDONTWRITEBYTECODE=1
exec python3 verifier.py "$@"
