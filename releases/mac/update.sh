#!/bin/bash
# Incorporate PC source changes only on the dedicated local branch. Never push.
set -euo pipefail
cd "$(dirname "$0")/../.."
if [[ $(git branch --show-current) != codex/macos || -n $(git status --porcelain) ]]; then
    echo "Use a clean codex/macos checkout. Save outstanding changes before syncing." >&2
    exit 1
fi
git fetch origin main
git merge --no-edit FETCH_HEAD
exec bash releases/mac/build.sh
