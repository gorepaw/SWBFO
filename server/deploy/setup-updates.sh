#!/bin/bash
# Sets up the portable update channel on the game server (docs/DISTRIBUTION.md,
# "The portable channel"). Run as ops, from a folder holding this script,
# swbfo-updates.py, swbfo-updates-meter.py, swbfo-updates-meter.{service,timer},
# swbfo-updates.nginx.conf and token.map ("Bearer <portable token>" 1;):
#
#   scp those to ops@<vps>:deploy-updates/ && ssh ops@<vps> 'bash deploy-updates/setup-updates.sh'
#
# Safe to run again (it's how the scripts are updated). Leaves the game
# server (swbfo-galaxy, UDP 7777-7899, /var/lib/swbfo) alone. Opens TCP 80
# (certificate challenges only) and 443.
set -euo pipefail
cd "$(dirname "$0")"
export DEBIAN_FRONTEND=noninteractive
say() { echo "[updates] $*"; }
DOMAIN=play.swbfo.com

need=()
for pkg in nginx certbot; do
  dpkg -s "$pkg" >/dev/null 2>&1 || need+=("$pkg")
done
if [ ${#need[@]} -gt 0 ]; then
  say "installing ${need[*]}"
  sudo apt-get update -q
  sudo apt-get install -y -q "${need[@]}"
fi
sudo rm -f /etc/nginx/sites-enabled/default

sudo install -d -m 755 /var/www/acme /var/log/swbfo-updates /var/lib/swbfo-updates /usr/local/lib/swbfo-updates
sudo install -d -m 755 -o ops -g ops /srv/swbfo-updates /srv/swbfo-updates/private /srv/swbfo-updates/incoming
sudo install -m 755 swbfo-updates.py /usr/local/bin/swbfo-updates
sudo install -m 755 swbfo-updates-meter.py /usr/local/lib/swbfo-updates/swbfo-updates-meter.py
sudo install -m 644 swbfo-updates-meter.service swbfo-updates-meter.timer /etc/systemd/system/
if [ -f token.map ]; then
  sudo install -m 600 token.map /etc/nginx/swbfo-updates-token.map
  rm -f token.map
fi
sudo test -s /etc/nginx/swbfo-updates-token.map || { echo "no /etc/nginx/swbfo-updates-token.map: send token.map"; exit 1; }

if ! sudo test -f /etc/letsencrypt/live/$DOMAIN/fullchain.pem; then
  say "certificate for $DOMAIN (HTTP-01 on port 80)"
  sudo tee /etc/nginx/sites-available/swbfo-updates >/dev/null <<CONF
server {
    listen 80;
    listen [::]:80;
    server_name $DOMAIN;
    location /.well-known/acme-challenge/ { root /var/www/acme; }
    location / { return 404; }
}
CONF
  sudo ln -sf /etc/nginx/sites-available/swbfo-updates /etc/nginx/sites-enabled/swbfo-updates
  sudo nginx -t
  sudo systemctl enable --now nginx
  sudo systemctl reload nginx
  sudo ufw allow 80/tcp comment 'http: certificate challenges for the portable channel'
  sudo certbot certonly --webroot -w /var/www/acme -d $DOMAIN -n --agree-tos --register-unsafely-without-email \
    --deploy-hook "systemctl reload nginx"
fi

sudo install -m 644 swbfo-updates.nginx.conf /etc/nginx/sites-available/swbfo-updates
sudo ln -sf /etc/nginx/sites-available/swbfo-updates /etc/nginx/sites-enabled/swbfo-updates
sudo nginx -t
sudo systemctl enable --now nginx
sudo systemctl reload nginx
sudo ufw allow 80/tcp comment 'http: certificate challenges for the portable channel'
sudo ufw allow 443/tcp comment 'https: the portable update channel'
sudo systemctl daemon-reload
sudo systemctl enable --now swbfo-updates-meter.timer
sudo systemctl start swbfo-updates-meter.service
say "ready: https://$DOMAIN/private/ ($(swbfo-updates usage))"
