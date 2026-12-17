#!/bin/sh
# Lance l'analyse audio et l'envoi UDP vers le robot.
set -eu
cd "$(dirname "$0")"
if [ ! -d .venv ]; then
    python3 -m venv .venv
fi
# shellcheck disable=SC1091
. .venv/bin/activate
python3 -m pip install -q -r requirements.txt
exec python3 audio_reactive.py "$@"
