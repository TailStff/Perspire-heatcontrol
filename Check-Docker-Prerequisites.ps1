[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$IP,
    [Parameter(Mandatory)][string]$User
)
$ErrorActionPreference = 'Stop'
if ($IP -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$' -or
    $User -notmatch '^[A-Za-z_][A-Za-z0-9_.-]{0,63}$') {
    throw 'Adresse ou utilisateur SSH invalide.'
}

# Diagnostic uniquement. Aucune commande ne modifie le système distant.
$diagnostic = @'
echo "=== Systeme ==="
uname -a
if [ -r /etc/os-release ]; then cat /etc/os-release; fi
if command -v dpkg >/dev/null 2>&1; then
  echo "Architecture Debian :"
  dpkg --print-architecture
fi
echo "=== Memoire et stockage ==="
free -m 2>/dev/null || true
df -h / /tmp
echo "=== Cgroups et systemes de fichiers ==="
grep -E 'cgroup|overlay' /proc/mounts || true
grep -E 'cgroup|overlay' /proc/filesystems || true
if [ -r /sys/fs/cgroup/cgroup.controllers ]; then
  echo "Controleurs cgroup v2 :"
  cat /sys/fs/cgroup/cgroup.controllers
fi
config="/boot/config-$(uname -r)"
if [ -r "$config" ]; then
  echo "Configuration du noyau :"
  grep -E '^CONFIG_(CGROUPS|CGROUP_CPUACCT|CGROUP_DEVICE|MEMCG|NAMESPACES|NET_NS|PID_NS|OVERLAY_FS|BRIDGE|BRIDGE_NETFILTER|VETH|NF_NAT|IP_NF_IPTABLES|SECCOMP|SECCOMP_FILTER)=' "$config" || true
elif [ -r /proc/config.gz ] && command -v zcat >/dev/null 2>&1; then
  echo "Configuration du noyau :"
  zcat /proc/config.gz | grep -E '^CONFIG_(CGROUPS|CGROUP_CPUACCT|CGROUP_DEVICE|MEMCG|NAMESPACES|NET_NS|PID_NS|OVERLAY_FS|BRIDGE|BRIDGE_NETFILTER|VETH|NF_NAT|IP_NF_IPTABLES|SECCOMP|SECCOMP_FILTER)=' || true
else
  echo "Configuration du noyau non disponible."
fi
echo "=== Reseau ==="
if command -v iptables >/dev/null 2>&1; then iptables --version; fi
if command -v ip >/dev/null 2>&1; then ip -4 route; fi
echo "=== Paquet Docker Ubuntu ==="
if command -v apt-cache >/dev/null 2>&1; then
  apt-cache policy docker.io containerd runc
fi
echo "=== Simulation apt (sans installation ni mise a jour) ==="
if command -v apt-get >/dev/null 2>&1; then
  apt-get -s -o Debug::NoLocking=1 install --no-install-recommends docker.io 2>&1
  echo "Code simulation : $?"
else
  echo "apt-get indisponible."
fi
'@
$diagnostic = $diagnostic.Replace([string][char]13,'')
$encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($diagnostic))
& ssh "$User@$IP" "printf %s '$encoded' | base64 -d | sh"
if ($LASTEXITCODE -ne 0) { throw "Connexion ou diagnostic SSH en échec ($LASTEXITCODE)." }
