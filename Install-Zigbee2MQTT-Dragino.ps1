[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$IP,
    [Parameter(Mandatory)][string]$User,
    [string]$Coordinator = '',
    [ValidateSet('auto','zstack','ember','deconz','zigate','zboss')][string]$Adapter = 'auto',
    [string]$MqttServer = 'mqtt://127.0.0.1:1883',
    [string]$ListenAddress = '0.0.0.0',
    [string]$TimeZone = 'Europe/Paris',
    [switch]$Install
)

$ErrorActionPreference = 'Stop'
if ($IP -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$' -or
    $User -notmatch '^[A-Za-z_][A-Za-z0-9_.-]{0,63}$') {
    throw 'Adresse ou utilisateur SSH invalide.'
}
if ($Coordinator -and $Coordinator -notmatch '^(/dev/serial/by-id/[A-Za-z0-9_.:+-]+|/dev/tty(USB|ACM)[0-9]+|tcp://[A-Za-z0-9.-]+:[0-9]{1,5})$') {
    throw 'Coordinateur invalide. Utilisez un chemin série ou tcp://hote:port.'
}
if ($Install -and -not $Coordinator) {
    throw 'Indiquez -Coordinator apres le diagnostic du coordinateur Zigbee.'
}
if ($MqttServer -notmatch '^mqtts?://[A-Za-z0-9.-]+:[0-9]{1,5}$' -or
    $ListenAddress -notmatch '^[0-9]{1,3}(\.[0-9]{1,3}){3}$' -or
    $TimeZone -notmatch '^[A-Za-z0-9_+-]+(/[A-Za-z0-9_+-]+)*$') {
    throw 'Adresse MQTT, adresse ecoute ou fuseau invalide.'
}
$mode = if ($Install) { 'install' } else { 'plan' }
$path = Join-Path $PSScriptRoot 'scripts/zigbee2mqtt-dragino.sh'
$shell = [IO.File]::ReadAllText($path).Replace([string][char]13,'')
$encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($shell))
# All arguments are restricted above before being quoted for the remote shell.
$command = "printf %s '$encoded' | base64 -d | sh -s -- '$mode' '$Coordinator' '$Adapter' '$MqttServer' '$ListenAddress' '$TimeZone'"
& ssh "$User@$IP" $command
if ($LASTEXITCODE -ne 0) { throw "Operation Zigbee2MQTT en echec ($LASTEXITCODE). Voir le diagnostic SSH." }
