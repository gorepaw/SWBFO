#!/bin/bash
# Removes the characters of accounts deleted on swbfo.com (docs/BACKEND.md):
# fetches the accounts API's list of deleted accounts and has swbfo_server
# remove every character they own. Run by swbfo-account-cleanup.service.
#
#   /etc/swbfo/api.url        the accounts API, e.g. https://swbfo.com/api
#   /etc/swbfo/server.header  "Authorization: Bearer <SERVER_TOKEN>" (root:swbfo, 0640)
#
# The whole list is applied each time: removing an already-removed account's
# characters is harmless, and a character that was online and saved again
# after an earlier run goes this time.
set -euo pipefail
DB=${1:-/var/lib/swbfo/swbfo.sqlite}
API=$(cat /etc/swbfo/api.url)
work=$(mktemp -d /var/lib/swbfo/cleanup.XXXXXX)
trap 'rm -rf "$work"' EXIT

curl -fsS --retry 3 --retry-all-errors -H @/etc/swbfo/server.header "$API/deleted?since=0" -o "$work/deleted.json"
# [{"account_id": 7, "deleted_at": ...}, ...] -> one id per line
grep -oE '"account_id":[0-9]+' "$work/deleted.json" | cut -d: -f2 > "$work/ids.txt" || true
if [ ! -s "$work/ids.txt" ]; then
  echo "no deleted accounts"
  exit 0
fi
/opt/swbfo/current/bin/swbfo_server --remove-accounts "$DB" "$work/ids.txt"
