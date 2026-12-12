#!/bin/sh
set -eu
cd "$(dirname "$0")"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
if curl -fsS --max-time 2 http://127.0.0.1:8501/ 2>/dev/null | grep -Fq '<title>课序'; then
    exec open http://127.0.0.1:8501/
fi
exec make web WEB_ARGS=--open
