#!/bin/bash
# Backs up the game server's database to R2 through the update Worker's
# write-only /backups route (docs/BACKEND.md). Run by swbfo-backup.service.
#
#   /etc/swbfo/backup.url      the Worker's backups URL, e.g. https://swbfo-updates.<account>.workers.dev/backups
#   /etc/swbfo/backup.header   "Authorization: Bearer <BACKUP_TOKEN>" (root:swbfo, 0640)
#
# SQLite's online backup copies a consistent snapshot while the server runs.
# Every run uploads daily/<stamp>; Sundays also weekly/<stamp>. The bucket's
# lifecycle rules expire them.
set -euo pipefail
DB=${1:-/var/lib/swbfo/swbfo.sqlite}
URL=$(cat /etc/swbfo/backup.url)
stamp=$(date -u +%Y-%m-%dT%H%MZ)
work=$(mktemp -d /var/lib/swbfo/backup.XXXXXX)
trap 'rm -rf "$work"' EXIT

sqlite3 "$DB" ".backup '$work/swbfo.sqlite'"
check=$(sqlite3 "$work/swbfo.sqlite" "PRAGMA integrity_check;")
if [ "$check" != "ok" ]; then
  echo "integrity check failed: $check" >&2
  exit 1
fi
zstd -q -19 "$work/swbfo.sqlite" -o "$work/swbfo.sqlite.zst"

put() {
  curl -fsS --retry 3 --retry-all-errors -X PUT -H @/etc/swbfo/backup.header \
    --data-binary @"$work/swbfo.sqlite.zst" "$URL/$1" >/dev/null
  echo "stored $1 ($(stat -c %s "$work/swbfo.sqlite.zst") bytes)"
}
put "daily/swbfo-$stamp.sqlite.zst"
if [ "$(date -u +%u)" = 7 ]; then
  put "weekly/swbfo-$stamp.sqlite.zst"
fi
