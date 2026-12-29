#!/bin/sh
set -eu
export LC_ALL=C DEBIAN_FRONTEND=noninteractive
mode=plan
if [ "$#" -gt 0 ]; then mode=$1; fi
case "$mode" in plan|install) ;; *) echo "Mode invalide" >&2; exit 2 ;; esac

[ "$(id -u)" -eq 0 ] || { echo "Execution root requise." >&2; exit 1; }
[ -r /etc/os-release ] || { echo "Systeme inconnu." >&2; exit 1; }
. /etc/os-release
[ "$ID" = ubuntu ] && [ "$VERSION_ID" = 22.04 ] &&
  [ "$(dpkg --print-architecture)" = armhf ] ||
  { echo "Ce script cible Ubuntu 22.04 armhf uniquement." >&2; exit 1; }
if command -v docker >/dev/null 2>&1; then
  echo "Docker est deja present. Verifier docker info avant de poursuivre." >&2
  exit 1
fi
keyring=/usr/share/keyrings/ubuntu-archive-keyring.gpg
[ -r "$keyring" ] || { echo "Trousseau Ubuntu absent. Aucun depot ajoute." >&2; exit 1; }
audit=$(dpkg --audit)
if [ -n "$audit" ]; then
  echo "Etat dpkg incomplet : examen manuel necessaire." >&2
  echo "$audit" >&2
  exit 1
fi
if [ "$mode" = install ] && { [ -e /etc/docker/daemon.json ] || [ -d /etc/systemd/system/docker.service.d ]; }; then
  echo "Configuration Docker existante : examen manuel necessaire." >&2
  exit 1
fi
echo "=== Disponibilite des modules du noyau ==="
for module in overlay veth bridge br_netfilter nf_nat ip_tables; do
  if [ -d "/sys/module/$module" ]; then
    echo "$module : charge ou integre"
  elif command -v modprobe >/dev/null 2>&1 && modprobe -n "$module" >/dev/null 2>&1; then
    echo "$module : disponible"
  else
    echo "$module : disponibilite a verifier"
  fi
done

work=$(mktemp -d /var/tmp/heat-control-apt.XXXXXXXX)
cleanup() {
  case "$work" in /var/tmp/heat-control-apt.*) rm -rf -- "$work" ;; esac
}
trap cleanup 0
trap 'exit 1' INT TERM
chmod 755 "$work"
mkdir -p "$work/lists/partial" "$work/archives/partial"
chmod 755 "$work/lists" "$work/archives"
if id _apt >/dev/null 2>&1; then
  chown _apt "$work/lists/partial" "$work/archives/partial"
fi
cat > "$work/sources.list" <<EOF
deb [arch=armhf signed-by=$keyring] http://ports.ubuntu.com/ubuntu-ports jammy main universe
deb [arch=armhf signed-by=$keyring] http://ports.ubuntu.com/ubuntu-ports jammy-updates main universe
deb [arch=armhf signed-by=$keyring] http://ports.ubuntu.com/ubuntu-ports jammy-security main universe
EOF
apt_hc() {
  apt-get -o "Dir::Etc::sourcelist=$work/sources.list" \
    -o Dir::Etc::sourceparts=- -o "Dir::State::lists=$work/lists/" \
    -o "Dir::Cache::archives=$work/archives/" -o Dir::Cache::pkgcache= \
    -o Dir::Cache::srcpkgcache= -o APT::Update::Error-Mode=any \
    -o Acquire::Languages=none "$@"
}
echo "=== Index Ubuntu temporaires, verifies par signature ==="
df -h /var/tmp /var/lib
apt_hc update
echo "=== Simulation de l'installation ==="
if ! apt_hc -s install --no-install-recommends docker.io > "$work/plan" 2>&1; then
  cat "$work/plan"
  exit 1
fi
cat "$work/plan"
if grep -Eq '^Remv |^Inst [^ ]+ \[|^Inst linux-(image|modules|headers)' "$work/plan"; then
  echo "Plan avec suppression, mise a niveau ou noyau : examen manuel requis." >&2
  exit 1
fi
if [ "$mode" = plan ]; then
  echo "Plan termine. Aucun paquet installe. Relancer avec -Install pour installer."
  exit 0
fi
echo "=== Installation Docker Ubuntu ==="
echo "Docker peut modifier les regles reseau et demarrer son service."
apt_hc -y --no-remove --no-install-recommends -o Dpkg::Options::=--force-confold install docker.io
echo "=== Verification ==="
docker version
docker info --format 'Storage driver: {{.Driver}}'
