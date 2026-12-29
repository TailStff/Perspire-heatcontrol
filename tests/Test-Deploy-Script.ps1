# Tests the deployment orchestration with local command doubles. No SSH or Docker calls are made.
$ErrorActionPreference = 'Stop'
$deployScript = Join-Path $PSScriptRoot '../Deploy-Dragino.ps1'

function ssh {
    param([string]$Target, [string]$Command)
    if ($Target -ne 'root@192.0.2.1') { throw 'Cible SSH inattendue.' }
    if ($Command -match "printf %s '([^']+)'") {
        $decoded = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($Matches[1]))
        if ($decoded.Contains('__HEAT_CONTROL_ARCH__=')) {
            $global:HCMock.Calls.Add('ssh:diagnostic')
            "__HEAT_CONTROL_ARCH__=$($global:HCMock.Arch)"
            '=== Systeme ==='
            if ($global:HCMock.Failure -eq 'diagnostic') {
                'Commande docker introuvable'
                $global:LASTEXITCODE = 21
                return
            }
        } elseif ($decoded.Contains('docker load -i')) {
            $global:HCMock.Calls.Add('ssh:deploy')
            if (-not $decoded.Contains('--mount type=volume,source=heat-control-data,target=/data') -or
                -not $decoded.Contains('sha256sum')) { throw 'Script distant incomplet.' }
            if ($global:HCMock.Failure -eq 'deploy') {
                $global:LASTEXITCODE = 1
                return
            }
            'Heat Control démarré.'
        } else { throw 'Commande SSH encodée inconnue.' }
    } elseif ($Command -match '^rm -f ') {
        $global:HCMock.Calls.Add('ssh:cleanup')
    } else { throw 'Commande SSH inattendue.' }
    $global:LASTEXITCODE = 0
}
function scp {
    $global:HCMock.Calls.Add('scp')
    if (-not (Test-Path -LiteralPath $args[0]) -or -not (Test-Path -LiteralPath $args[1])) { throw 'Fichiers absents.' }
    $global:LASTEXITCODE = if ($global:HCMock.Failure -eq 'scp') { 1 } else { 0 }
}
function docker {
    $arguments = @($args)
    $global:HCMock.Calls.Add('docker:' + $arguments[0])
    if ($arguments[0] -eq 'buildx' -and $arguments[2] -ne '--platform') { throw 'Plateforme absente.' }
    if ($arguments[0] -eq 'save') {
        [IO.File]::WriteAllText($arguments[2], 'archive de test')
    }
    $global:LASTEXITCODE = if ($global:HCMock.Failure -eq 'build' -and $arguments[0] -eq 'buildx') { 1 } else { 0 }
}
function Test-Scenario {
    param([string]$Failure, [string]$Arch, [bool]$Deploy, [string]$ExpectedCalls, [bool]$ShouldFail)
    $global:HCMock = @{ Failure = $Failure; Arch = $Arch; Calls = [Collections.Generic.List[string]]::new() }
    $failed = $false
    try { & $deployScript -IP '192.0.2.1' -User root -Deploy:$Deploy 6>$null | Out-Null }
    catch { $failed = $true }
    if ($failed -ne $ShouldFail -or ($global:HCMock.Calls -join ',') -ne $ExpectedCalls) {
        throw "Scénario $Failure/$Arch incorrect, échec=$failed, appels=$($global:HCMock.Calls -join ',')."
    }
}
try {
    Test-Scenario '' 'armv7l' $false 'ssh:diagnostic' $false
    Test-Scenario '' 'armv7l' $true 'ssh:diagnostic,docker:buildx,docker:save,scp,ssh:deploy' $false
    Test-Scenario '' 'aarch64' $true 'ssh:diagnostic,docker:buildx,docker:save,scp,ssh:deploy' $false
    Test-Scenario '' 'x86_64' $true 'ssh:diagnostic,docker:buildx,docker:save,scp,ssh:deploy' $false
    Test-Scenario '' 'unknown' $true 'ssh:diagnostic' $true
    Test-Scenario 'diagnostic' 'armv7l' $true 'ssh:diagnostic' $true
    Test-Scenario 'build' 'armv7l' $true 'ssh:diagnostic,docker:buildx' $true
    Test-Scenario 'scp' 'armv7l' $true 'ssh:diagnostic,docker:buildx,docker:save,scp,ssh:cleanup' $true
    Test-Scenario 'deploy' 'armv7l' $true 'ssh:diagnostic,docker:buildx,docker:save,scp,ssh:deploy,ssh:cleanup' $true
    Write-Host 'Tests du script de déploiement réussis.'
} finally {
    Remove-Variable HCMock -Scope Global -ErrorAction SilentlyContinue
}
