#!/bin/sh
set -eu
umask 077
mkdir -p /data
if [ ! -s /data/admin-password ]; then
  openssl rand -hex 24 > /data/admin-password
fi
if [ ! -s /data/server.key ] || [ ! -s /data/server.crt ]; then
  openssl req -x509 -newkey rsa:2048 -sha256 -nodes -days 365 -keyout /data/server.key -out /data/server.crt -subj '/CN=Heat Control' 2>/dev/null
fi
exec /app/heat-control
