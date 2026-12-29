[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$IP,
    [Parameter(Mandatory)][string]$User,
    [switch]$Deploy
)
$ErrorActionPreference = 'Stop'
if ($IP -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$' -or
    $User -notmatch '^[A-Za-z_][A-Za-z0-9_.-]{0,63}$') {
    throw 'Adresse ou utilisateur SSH invalide.'
}
$target = "$User@$IP"
function Invoke-Dragino {
    param([string]$Command)
    $output = & ssh $target $Command
    if ($LASTEXITCODE -ne 0) {
        $code = $LASTEXITCODE
        $output | ForEach-Object { Write-Host $_ }
        if ($code -eq 21) { throw 'Commande docker introuvable dans la session SSH du Dragino.' }
        if ($code -eq 22) { throw 'Docker est présent, mais son moteur ne répond pas. Voir le message Docker ci-dessus.' }
        throw "Commande SSH en échec ($code)."
    }
    return $output
}
function Invoke-DockerChecked {
    param([string[]]$Arguments)
    & docker @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Commande Docker en échec ($LASTEXITCODE)." }
}

$diagnostic = @'
PATH="$PATH:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
export PATH
printf '__HEAT_CONTROL_ARCH__=%s\n' "$(uname -m)"
echo "=== Systeme ==="
uname -m
if [ -r /etc/os-release ]; then
  grep -E '^(NAME|VERSION|ID)=' /etc/os-release || true
fi
df -h / /var/tmp
echo "=== Conteneurs et outils ==="
for tool in docker dockerd docker-compose podman nerdctl containerd ctr chirpstack; do
  location=$(command -v "$tool" 2>/dev/null) || location=''
  if [ -n "$location" ]; then echo "$tool : $location"; fi
done
for path in /usr/bin/docker /usr/local/bin/docker /usr/sbin/dockerd /usr/local/sbin/dockerd /snap/bin/docker /var/run/docker.sock /run/containerd/containerd.sock /usr/local/chirpstack/docker-compose.yml; do
  if [ -e "$path" ]; then ls -ld "$path"; fi
done
echo "=== Services ==="
if command -v systemctl >/dev/null 2>&1; then
  systemctl show docker.service containerd.service chirpstack.service -p Id -p LoadState -p ActiveState 2>/dev/null || true
fi
echo "=== Processus concernes ==="
for file in /proc/[0-9]*/comm; do
  if [ -r "$file" ]; then
    IFS= read -r name < "$file" || true
    case "$name" in *docker*|*containerd*|*chirpstack*|*podman*) echo "$name" ;; esac
  fi
done
if ! command -v docker >/dev/null 2>&1; then
  echo "Commande docker introuvable dans le PATH de la session SSH."
  exit 21
fi
if ! docker info >/dev/null; then
  echo "La commande docker existe mais docker info a echoue."
  exit 22
fi
echo "Docker accessible"
echo "Stockage disponible :"
df -h / /var/tmp
echo "Mémoire :"
free -m 2>/dev/null || true
echo "Conteneur Heat Control :"
docker ps -a --filter name=heat-control --format '{{.Names}} {{.Status}}'
echo "Écoute sur 1883 et 4443 :"
if command -v ss >/dev/null 2>&1; then ss -lnt | grep -E ':(1883|4443)[[:space:]]' || true
elif command -v netstat >/dev/null 2>&1; then netstat -lnt | grep -E ':(1883|4443)[[:space:]]' || true
fi
'@
$diagnostic = $diagnostic.Replace([string][char]13,'')
$encodedDiagnostic = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($diagnostic))
$diagnosticOutput = @(Invoke-Dragino "printf %s '$encodedDiagnostic' | base64 -d | sh")
$architecture = $null
foreach ($line in $diagnosticOutput) {
    if ($line -match '^__HEAT_CONTROL_ARCH__=(.+)$') { $architecture = $Matches[1].Trim(); break }
}
if (-not $architecture) { throw 'Architecture absente du diagnostic SSH.' }
$platform = switch -Regex ($architecture) {
    '^(aarch64|arm64)$' { 'linux/arm64'; break }
    '^armv7' { 'linux/arm/v7'; break }
    '^(x86_64|amd64)$' { 'linux/amd64'; break }
    default { throw "Architecture non prise en charge : $architecture" }
}
Write-Host "Architecture : $architecture ($platform)"
$diagnosticOutput | Where-Object { $_ -notmatch '^__HEAT_CONTROL_ARCH__=' } | ForEach-Object { Write-Host $_ }
if (-not $Deploy) {
    Write-Host 'Diagnostic terminé. Aucun déploiement effectué. Utilisez -Deploy pour déployer.'
    return
}

$id = [guid]::NewGuid().ToString('N')
$archive = Join-Path ([IO.Path]::GetTempPath()) "heat-control-$id.tar"
$remote = "/var/tmp/heat-control-$id.tar"
$helper = Join-Path ([IO.Path]::GetTempPath()) "heat-control-usb-$id.py"
$remoteHelper = "/var/tmp/heat-control-usb-$id.py"
$uploaded = $false
try {
    Invoke-DockerChecked @('buildx','build','--platform',$platform,'--load','-t','heat-control:0.1',$PSScriptRoot)
    Invoke-DockerChecked @('save','-o',$archive,'heat-control:0.1')
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::Copy((Join-Path $PSScriptRoot 'host/usb-helper.py'),$helper)
    $helperHash = (Get-FileHash -LiteralPath $helper -Algorithm SHA256).Hash.ToLowerInvariant()
    $uploaded = $true
    & scp $archive $helper "$($target):/var/tmp/"
    if ($LASTEXITCODE -ne 0) { throw 'Transfert SCP en échec.' }
    $script = @'
set -eu
PATH="$PATH:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
export PATH
archive='__ARCHIVE__'
expected='__HASH__'
helper='__HELPER__'
helper_hash='__HELPER_HASH__'
helper_path='/usr/local/lib/heat-control/usb-helper.py'
unit_path='/etc/systemd/system/heat-control-usb.service'
usb_changed=0
usb_backup=''
usb_enabled=0
usb_running=0
candidate='heat-control-new-__ID__'
backup='heat-control-backup-__ID__'
new_id=''
old_stopped=0
old_renamed=0
success=0
cleanup() {
  result=$?
  if [ "$success" -ne 1 ]; then
    if [ -n "$new_id" ]; then
      echo "Diagnostic du conteneur candidat avant suppression :" >&2
      docker inspect -f 'Etat={{.State.Status}} code={{.State.ExitCode}} erreur={{.State.Error}}' "$new_id" >&2 || true
      docker logs --tail 80 "$new_id" >&2 || true
    fi
    if [ -n "$new_id" ]; then docker rm -f "$new_id" >/dev/null 2>&1 || true; fi
    if [ "$old_renamed" -eq 1 ]; then docker rename "$backup" heat-control || true; fi
    if [ "$old_stopped" -eq 1 ]; then
      if ! docker start heat-control >/dev/null 2>&1; then
        echo "Impossible de redémarrer l’ancien conteneur. Vérifiez docker logs heat-control et la sauvegarde de la base." >&2
      else
        sleep 2
        if [ "$(docker inspect -f '{{.State.Status}}' heat-control 2>/dev/null || true)" != running ]; then
          echo "L’ancien conteneur ne reste pas actif. Vérifiez ses journaux et la sauvegarde de la base." >&2
          docker logs --tail 30 heat-control >&2 || true
        fi
      fi
    fi
    if [ "$usb_changed" -eq 1 ]; then
      systemctl stop heat-control-usb.service >/dev/null 2>&1 || true
      if [ -f "$usb_backup/helper" ]; then cp -p "$usb_backup/helper" "$helper_path"; else rm -f "$helper_path"; fi
      if [ -f "$usb_backup/unit" ]; then cp -p "$usb_backup/unit" "$unit_path"; else rm -f "$unit_path"; fi
      if [ "$usb_enabled" -eq 0 ]; then systemctl disable heat-control-usb.service >/dev/null 2>&1 || true; fi
      systemctl daemon-reload || true
      if [ "$usb_running" -eq 1 ]; then systemctl start heat-control-usb.service || true; fi
    fi
  fi
  rm -f "$archive" "$helper"
  if [ -n "$usb_backup" ]; then rm -rf -- "$usb_backup"; fi
  exit "$result"
}
trap cleanup 0
trap 'exit 1' INT TERM
set -- $(sha256sum "$archive")
[ "$1" = "$expected" ] || { echo "SHA256 incorrect" >&2; exit 1; }
set -- $(sha256sum "$helper")
[ "$1" = "$helper_hash" ] || { echo "SHA256 du service USB incorrect" >&2; exit 1; }
[ "$(id -u)" -eq 0 ] || { echo "Déploiement USB : accès root requis." >&2; exit 1; }
for tool in systemctl python3 mount umount blkid install; do
  command -v "$tool" >/dev/null || { echo "Outil requis absent : $tool" >&2; exit 1; }
done
for file in "$helper_path" "$unit_path"; do
  if [ -L "$file" ] || { [ -e "$file" ] && ! grep -q '^# Managed by Heat Control' "$file"; }; then
    echo "Fichier existant non géré par Heat Control : $file" >&2; exit 1
  fi
done
docker load -i "$archive"
usb_backup=$(mktemp -d /var/tmp/heat-control-usb-backup.XXXXXXXX)
if [ -f "$helper_path" ]; then cp -p "$helper_path" "$usb_backup/helper"; fi
if [ -f "$unit_path" ]; then cp -p "$unit_path" "$usb_backup/unit"; fi
if systemctl is-enabled --quiet heat-control-usb.service 2>/dev/null; then usb_enabled=1; fi
if systemctl is-active --quiet heat-control-usb.service 2>/dev/null; then usb_running=1; fi
usb_changed=1
install -d -m 0755 /usr/local/lib/heat-control /run/heat-control-usb
install -m 0755 "$helper" "$helper_path"
cat > "$unit_path" <<'UNIT'
# Managed by Heat Control
[Unit]
Description=Heat Control USB export helper
After=local-fs.target
Before=docker.service
[Service]
ExecStartPre=/usr/bin/install -d -m 0755 /run/heat-control-usb
ExecStart=/usr/bin/python3 /usr/local/lib/heat-control/usb-helper.py
Restart=on-failure
RestartSec=2
UMask=0077
[Install]
WantedBy=multi-user.target
UNIT
chmod 0644 "$unit_path"
systemctl daemon-reload
systemctl enable heat-control-usb.service
systemctl restart heat-control-usb.service
attempt=0
while [ ! -S /run/heat-control-usb/control.sock ] && [ "$attempt" -lt 10 ]; do
  attempt=$((attempt + 1)); sleep 1
done
[ -S /run/heat-control-usb/control.sock ] || { echo "Service USB indisponible." >&2; exit 1; }
if docker container inspect heat-control >/dev/null 2>&1; then
  label=$(docker inspect -f '{{ index .Config.Labels "org.perspire.service" }}' heat-control)
  [ "$label" = 'heat-control' ] || { echo "Conteneur existant sans étiquette Heat Control reconnue. Intervention manuelle requise." >&2; exit 1; }
  running=$(docker inspect -f '{{.State.Running}}' heat-control)
  if [ "$running" = true ]; then docker stop heat-control >/dev/null; old_stopped=1; fi
  docker rename heat-control "$backup"
  old_renamed=1
fi
new_id=$(docker create --name "$candidate" --label org.perspire.service=heat-control \
  --network host --read-only --tmpfs /tmp --security-opt no-new-privileges \
  --restart unless-stopped --mount type=volume,source=heat-control-data,target=/data \
  --mount type=bind,source=/run/heat-control-usb,target=/run/heat-control-usb,readonly heat-control:0.1)
docker start "$new_id" >/dev/null
ready=0
attempt=0
while [ "$attempt" -lt 30 ]; do
  if docker exec "$new_id" /app/heat-control --healthcheck >/dev/null 2>&1; then ready=1; break; fi
  attempt=$((attempt + 1))
  sleep 2
done
[ "$ready" -eq 1 ] || { echo "Le service HTTPS ne démarre pas" >&2; exit 1; }
docker rename "$new_id" heat-control
success=1
echo "Heat Control démarré sur le port 4443."
if [ "$old_renamed" -eq 1 ]; then echo "Ancien conteneur conservé : $backup"; fi
'@
    $script = $script.Replace('__ARCHIVE__',$remote).Replace('__HASH__',$hash).Replace('__HELPER__',$remoteHelper).Replace('__HELPER_HASH__',$helperHash).Replace('__ID__',$id).Replace([string][char]13,'')
    $encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($script))
    Invoke-Dragino "printf %s '$encoded' | base64 -d | sh" | ForEach-Object { Write-Host $_ }
    $uploaded = $false
    Write-Host "Interface : https://$($IP):4443"
    Write-Host 'Utilisateur : admin'
    Write-Host "Pour lire le mot de passe initial du compte admin : ssh $target docker exec heat-control cat /data/admin-password"
}
finally {
    if (Test-Path -LiteralPath $archive) { Remove-Item -LiteralPath $archive }
    if (Test-Path -LiteralPath $helper) { Remove-Item -LiteralPath $helper }
    if ($uploaded) {
        & ssh $target "rm -f '$remote' '$remoteHelper'" 2>$null | Out-Null
    }
}
