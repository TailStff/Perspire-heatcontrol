#!/bin/sh
# Standalone Zigbee2MQTT installation. Existing data is never overwritten.
set -eu
PATH="$PATH:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
export PATH

mode=${1:-plan}
coordinator=${2:-}
adapter=${3:-auto}
mqtt=${4:-mqtt://127.0.0.1:1883}
listen=${5:-0.0.0.0}
timezone=${6:-Europe/Paris}
image=ghcr.io/koenkk/zigbee2mqtt:latest
name=zigbee2mqtt
root=/opt/zigbee2mqtt
data=$root/data
marker=$root/.managed-by-perspire

fail() { echo "Erreur : $*" >&2; exit 1; }
case "$mode" in plan|install) ;; *) fail "Mode inconnu." ;; esac
case "$adapter" in auto|zstack|ember|deconz|zigate|zboss) ;; *) fail "Adaptateur invalide." ;; esac
printf '%s\n' "$mqtt" | grep -Eq '^mqtts?://[A-Za-z0-9.-]+:[0-9]{1,5}$' || fail "Adresse MQTT invalide."
printf '%s\n' "$listen" | grep -Eq '^[0-9]{1,3}(\.[0-9]{1,3}){3}$' || fail "Adresse d'écoute invalide."
printf '%s\n' "$timezone" | grep -Eq '^[A-Za-z0-9_+-]+(/[A-Za-z0-9_+-]+)*$' || fail "Fuseau invalide."

case "$(uname -m)" in
  armv7*) platform=linux/arm/v7 ;;
  aarch64|arm64) platform=linux/arm64 ;;
  x86_64|amd64) platform=linux/amd64 ;;
  *) fail "Architecture non prise en charge : $(uname -m)." ;;
esac
echo "Architecture : $platform"
echo "Interface : http://$listen:4444 (0.0.0.0 signifie toutes les interfaces)"
echo "MQTT : $mqtt"
echo "Données : $data"
echo "=== Coordinateurs série détectés ==="
found=0
for port in /dev/serial/by-id/* /dev/ttyUSB* /dev/ttyACM*; do
  if [ -c "$port" ]; then ls -l "$port"; found=1; fi
done
if [ "$found" -eq 0 ]; then echo "Aucun port série détecté."; fi
echo "=== Ressources ==="
df -h / /opt 2>/dev/null || df -h /
free -m 2>/dev/null || true
echo "=== Port 4444 ==="
if command -v ss >/dev/null 2>&1; then
  ss -lnt | grep -E ':4444[[:space:]]' || true
elif command -v netstat >/dev/null 2>&1; then
  netstat -lnt | grep -E ':4444[[:space:]]' || true
fi
command -v docker >/dev/null 2>&1 || fail "Docker absent."
docker info >/dev/null 2>&1 || fail "Docker ne répond pas."
docker ps -a --filter "name=^/$name$" --format '{{.Names}} {{.Status}}'
if [ "$mode" = plan ]; then
  echo "Diagnostic terminé. Aucun changement effectué."
  exit 0
fi

[ "$(id -u)" -eq 0 ] || fail "Installation réservée à root."
printf '%s\n' "$coordinator" | grep -Eq '^(/dev/serial/by-id/[A-Za-z0-9_.:+-]+|/dev/tty(USB|ACM)[0-9]+|tcp://[A-Za-z0-9.-]+:[0-9]{1,5})$' ||
  fail "Indiquez un coordinateur valide."
if docker container inspect "$name" >/dev/null 2>&1; then
  label=$(docker inspect -f '{{ index .Config.Labels "org.perspire.service" }}' "$name")
  [ "$label" = zigbee2mqtt ] || fail "Conteneur du même nom non géré par ce script."
  echo "Conteneur déjà installé. Aucune modification effectuée."
  exit 0
fi
case "$coordinator" in
  tcp://*) serial=$coordinator; usb='' ;;
  *)
    [ -c "$coordinator" ] || fail "Périphérique série absent : $coordinator."
    serial=/dev/zigbee
    usb=$coordinator ;;
esac
if command -v ss >/dev/null 2>&1; then
  listening=$(ss -lnt)
elif command -v netstat >/dev/null 2>&1; then
  listening=$(netstat -lnt)
else
  fail "ss ou netstat est nécessaire pour vérifier le port 4444."
fi
if printf '%s\n' "$listening" | grep -Eq ':4444[[:space:]]'; then
  fail "Le port 4444 est déjà utilisé."
fi
if [ -L "$root" ] || [ -L "$data" ] || [ -L "$marker" ]; then
  fail "Chemin d'installation symbolique refusé."
fi
if [ -e "$root" ] && [ ! -f "$marker" ]; then
  fail "$root existe et n'est pas géré par ce script."
fi

echo "Téléchargement de $image pour $platform..."
docker pull --platform "$platform" "$image"

if [ ! -e "$root" ]; then
  mkdir -m 0700 "$root"
  : > "$marker"
fi
mkdir -p "$data"
chmod 0700 "$data"
if [ -L "$data/configuration.yaml" ]; then fail "Configuration symbolique refusée."; fi
if [ ! -e "$data/configuration.yaml" ]; then
  # Use a private token for the local web interface.
  token=$(od -An -N24 -tx1 /dev/urandom | tr -d ' \n')
  [ "${#token}" -eq 48 ] || fail "Génération du jeton impossible."
  temp=$(mktemp "$data/.configuration.XXXXXXXX")
  chmod 0600 "$temp"
  {
    printf 'version: 5\nmqtt:\n  server: "%s"\n  base_topic: zigbee2mqtt\n' "$mqtt"
    printf 'serial:\n  port: "%s"\n' "$serial"
    if [ "$adapter" != auto ]; then printf '  adapter: %s\n' "$adapter"; fi
    printf 'frontend:\n  enabled: true\n  host: "%s"\n  port: 4444\n  auth_token: "%s"\n' "$listen" "$token"
    printf 'homeassistant:\n  enabled: false\n'
  } > "$temp"
  mv "$temp" "$data/configuration.yaml"
else
  echo "Configuration existante conservée. Les paramètres fournis ne la remplacent pas."
fi

created=0
success=0
cleanup() {
  result=$?
  if [ "$created" -eq 1 ] && [ "$success" -ne 1 ]; then
    echo "Démarrage en échec. Journaux du conteneur :" >&2
    docker logs --tail 80 "$name" >&2 || true
    docker rm -f "$name" >/dev/null 2>&1 || true
    echo "Conteneur créé retiré. Les données restent dans $data." >&2
  fi
  exit "$result"
}
trap cleanup 0
trap 'exit 1' INT TERM
set -- docker create --name "$name" --label org.perspire.service=zigbee2mqtt \
  --network host --restart unless-stopped --stop-timeout 60 \
  --mount "type=bind,source=$data,target=/app/data" -e "TZ=$timezone"
if [ -n "$usb" ]; then set -- "$@" --device "$usb:/dev/zigbee"; fi
"$@" "$image" >/dev/null
created=1
docker start "$name" >/dev/null
probe=$listen
if [ "$probe" = 0.0.0.0 ]; then probe=127.0.0.1; fi
ready=0
attempt=0
while [ "$attempt" -lt 45 ]; do
  [ "$(docker inspect -f '{{.State.Running}}' "$name")" = true ] || break
  if docker exec "$name" node -e 'const s=require("net").connect(4444,process.argv[1]); s.on("connect",()=>{s.end();process.exit(0)}); s.on("error",()=>process.exit(1)); s.setTimeout(1500,()=>process.exit(1));' "$probe" >/dev/null 2>&1; then
    ready=1
    break
  fi
  attempt=$((attempt + 1))
  sleep 2
done
[ "$ready" -eq 1 ] || fail "Interface Zigbee2MQTT indisponible."
success=1
echo "Zigbee2MQTT démarré. Interface : http://$probe:4444"
echo "Jeton d'accès dans $data/configuration.yaml (auth_token)."
