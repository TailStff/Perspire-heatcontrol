[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$IP,
    [Parameter(Mandatory)][string]$User,
    [switch]$Install
)
$ErrorActionPreference = 'Stop'
if ($IP -notmatch '^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$' -or
    $User -notmatch '^[A-Za-z_][A-Za-z0-9_.-]{0,63}$') {
    throw 'Adresse ou utilisateur SSH invalide.'
}
$mode = if ($Install) { 'install' } else { 'plan' }
$path = Join-Path $PSScriptRoot 'scripts/docker-dragino.sh'
$shell = [IO.File]::ReadAllText($path).Replace([string][char]13,'')
$encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($shell))
$wrapper = @'
umask 077; tmp=$(mktemp /var/tmp/heat-control-docker.XXXXXXXX) || exit 1; trap 'rm -f -- "$tmp"' 0; trap 'exit 1' INT TERM; printf %s '__DATA__' | base64 -d > "$tmp" || exit 1; sh "$tmp" __MODE__; exit $?
'@
$wrapper = $wrapper.Replace('__DATA__',$encoded).Replace('__MODE__',$mode).Replace([string][char]13,'')
& ssh "$User@$IP" $wrapper
if ($LASTEXITCODE -ne 0) { throw "Operation SSH en echec ($LASTEXITCODE). Examiner le diagnostic ci-dessus." }
