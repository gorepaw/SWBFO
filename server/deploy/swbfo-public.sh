#!/bin/bash
# Pushes the game's public data to swbfo.com (docs/BACKEND.md, Public galaxy data): who is
# online, faction balance, leaderboards and character profiles, for the galaxy and character
# pages. Run every 2 minutes by swbfo-public.timer.
#
#   /etc/swbfo/api.url        the accounts API, e.g. https://swbfo.com/api
#   /etc/swbfo/server.header  "Authorization: Bearer <SERVER_TOKEN>" (root:swbfo, 0640)
#   /var/lib/swbfo/status.json  written every 30 s by swbfo_server --status-file
#   /etc/swbfo/staff_accounts  optional: staff account ids (commas, spaces or lines), whose
#                              characters are left out
#
# swbfo_public_export opens the database read-only (the server keeps writing it) and prints one
# JSON document. Nothing private is in it: no account ids, emails, positions, inventories,
# credits or exact times, no Game Masters, staff or characters without an account. The Worker refuses a body over 1 MB, so this does too.
set -euo pipefail
DB=${1:-/var/lib/swbfo/swbfo.sqlite}
STATUS=${2:-/var/lib/swbfo/status.json}
API=$(cat /etc/swbfo/api.url)
work=$(mktemp -d /var/lib/swbfo/public.XXXXXX)
trap 'rm -rf "$work"' EXIT
hide=
if [ -r /etc/swbfo/staff_accounts ]; then
  hide=$(tr -s ' \t\r\n' ',' < /etc/swbfo/staff_accounts | sed 's/^,//; s/,$//')
fi

/opt/swbfo/current/bin/swbfo_public_export --db "$DB" --status-file "$STATUS" \
  --game /opt/swbfo/current/game --out "$work/public.json" ${hide:+--hide-accounts "$hide"}
size=$(stat -c %s "$work/public.json")
if [ "$size" -gt 1000000 ]; then
  echo "export is $size bytes: over the Worker's 1 MB limit, not pushed" >&2
  exit 1
fi
curl -fsS --retry 2 --retry-all-errors --max-time 60 -H @/etc/swbfo/server.header \
  -H 'Content-Type: application/json' --data-binary @"$work/public.json" "$API/public"
echo " ($size bytes)"
