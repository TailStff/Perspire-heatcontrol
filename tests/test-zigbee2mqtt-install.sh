#!/bin/sh
# Run in a disposable Linux container as root. Docker is replaced by a stub.
set -eu
source_script=${1:-/work/scripts/zigbee2mqtt-dragino.sh}
tmp=$(mktemp -d /tmp/z2m-test.XXXXXXXX)
case "$tmp" in /tmp/z2m-test.*) ;; *) exit 1 ;; esac
trap 'rm -rf -- "$tmp"' 0
mkdir "$tmp/bin"
export MOCK_STATE="$tmp/state"
mkdir "$MOCK_STATE"
tr -d '\r' < "$source_script" | sed "s|^root=/opt/zigbee2mqtt$|root=$tmp/install|" > "$tmp/install.sh"
cat > "$tmp/bin/docker" <<'STUB'
#!/bin/sh
set -eu
echo "$*" >> "$MOCK_STATE/calls"
case "$1" in
  info|ps|pull|exec) exit 0 ;;
  container) [ "$2" = inspect ] && [ -f "$MOCK_STATE/created" ] ;;
  inspect)
    case "$3" in
      *Labels*) echo "${MOCK_LABEL:-zigbee2mqtt}" ;;
      *Running*) if [ -f "$MOCK_STATE/running" ]; then echo true; else echo false; fi ;;
      *) exit 1 ;;
    esac ;;
  create) : > "$MOCK_STATE/created"; echo test-id ;;
  start)
    [ "${MOCK_FAIL_START:-0}" = 0 ] || exit 1
    : > "$MOCK_STATE/running" ;;
  logs) echo 'test startup failure' ;;
  rm) rm -f "$MOCK_STATE/created" "$MOCK_STATE/running" ;;
  *) exit 1 ;;
esac
STUB
cat > "$tmp/bin/ss" <<'STUB'
#!/bin/sh
if [ "${MOCK_PORT_BUSY:-0}" = 1 ]; then echo 'LISTEN 0 10 0.0.0.0:4444 0.0.0.0:*'; fi
STUB
chmod +x "$tmp/bin/docker" "$tmp/bin/ss"
export PATH="$tmp/bin:$PATH"
run() { sh "$tmp/install.sh" "$@"; }
run plan '' auto mqtt://127.0.0.1:1883 0.0.0.0 Europe/Paris >/dev/null
[ ! -e "$tmp/install" ]
if MOCK_PORT_BUSY=1 run install tcp://192.168.10.50:6638 ember mqtt://127.0.0.1:1883 0.0.0.0 Europe/Paris >/dev/null 2>&1; then
  echo 'Port occupé accepté' >&2; exit 1
fi
run install tcp://192.168.10.50:6638 ember mqtt://127.0.0.1:1883 127.0.0.1 Europe/Paris >/dev/null
config="$tmp/install/data/configuration.yaml"
grep -q 'port: "tcp://192.168.10.50:6638"' "$config"
grep -q 'adapter: ember' "$config"
grep -q 'port: 4444' "$config"
grep -Eq 'auth_token: "[0-9a-f]{48}"' "$config"
cp "$config" "$tmp/original"
run install tcp://192.168.10.50:6638 ember mqtt://127.0.0.1:1883 127.0.0.1 Europe/Paris >/dev/null
cmp "$config" "$tmp/original"
if MOCK_LABEL=other run install tcp://192.168.10.50:6638 ember mqtt://127.0.0.1:1883 127.0.0.1 Europe/Paris >/dev/null 2>&1; then
  echo 'Conteneur non géré accepté' >&2; exit 1
fi
rm -f "$MOCK_STATE/created" "$MOCK_STATE/running"
if MOCK_FAIL_START=1 run install tcp://192.168.10.50:6638 ember mqtt://127.0.0.1:1883 127.0.0.1 Europe/Paris >/dev/null 2>&1; then
  echo 'Échec de démarrage ignoré' >&2; exit 1
fi
[ ! -e "$MOCK_STATE/created" ]
cmp "$config" "$tmp/original"
echo 'Tests de installation Zigbee2MQTT réussis.'
