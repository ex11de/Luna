#!/usr/bin/env sh
# Downloads the official AGPL-3.0 text into LICENSE (run once, then commit it).
set -eu
cd "$(dirname "$0")/.."
curl -fsSL https://www.gnu.org/licenses/agpl-3.0.txt -o LICENSE
head -n 3 LICENSE
echo "LICENSE written. Commit it."
