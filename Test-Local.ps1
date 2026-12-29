# Requires PowerShell 7 and Docker. Creates isolated, disposable test containers.
[CmdletBinding()]
param([string]$Image = 'heat-control:0.1')
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSVersion.Major -lt 7) { throw 'PowerShell 7 est requis.' }
$suffix = [guid]::NewGuid().ToString('N').Substring(0,12)
$network = "hc-test-net-$suffix"
$broker = "hc-test-mqtt-$suffix"
$app = "hc-test-app-$suffix"
$networkCreated = $false
function Invoke-DockerChecked {
    param([string[]]$Arguments)
    $result = & docker @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Échec de Docker ($($Arguments[0]))." }
    return $result
}
try {
    $null = Invoke-DockerChecked @('network','create',$network)
    $networkCreated = $true
    $config = (Resolve-Path -LiteralPath "$PSScriptRoot/tests/mosquitto.conf").Path
    $null = Invoke-DockerChecked @('run','--rm','-d','--name',$broker,'--network',$network,
        '--mount',"type=bind,source=$config,target=/mosquitto/config/mosquitto.conf,readonly",'eclipse-mosquitto:2')
    $null = Invoke-DockerChecked @('run','-d','--name',$app,'--network',$network,
        '-p','127.0.0.1::4443',$Image)
    $portLine = Invoke-DockerChecked @('port',$app,'4443/tcp')
    $port = [int]($portLine -split ':')[-1]
    $base = "https://127.0.0.1:$port"
    $password = $null
    for ($i=0; $i -lt 120; $i++) {
        Start-Sleep -Milliseconds 500
        $candidate = & docker exec $app sh -c 'cat /data/admin-password 2>/dev/null'
        if ($LASTEXITCODE -eq 0 -and $candidate) { $password = $candidate.Trim(); break }
    }
    if (-not $password) { throw 'Mot de passe de test indisponible.' }
    $webSession = [Microsoft.PowerShell.Commands.WebRequestSession]::new()
    function Invoke-TestApi {
        param([string]$Path, [string]$Method = 'GET', $Body = $null)
        $parameters = @{ Uri = "$base/api/$Path"; Method = $Method; WebSession = $webSession; SkipCertificateCheck = $true; TimeoutSec = 15; DisableKeepAlive = $true }
        if ($null -ne $Body) {
            $parameters.ContentType = 'application/json'
            $parameters.Body = $Body | ConvertTo-Json -Depth 20 -Compress
        }
        $response = Invoke-RestMethod @parameters
        if ($response -is [array]) {
            foreach ($item in $response) { Write-Output $item }
        } else {
            $response
        }
    }
    $httpsReady = $false
    for ($i=0; $i -lt 120; $i++) {
        try {
            $null = Invoke-TestApi 'login' 'POST' @{ username = 'admin'; password = $password }
            $null = Invoke-TestApi 'lorawan/status'
            $httpsReady = $true
            break
        } catch {
            Start-Sleep -Milliseconds 500
        }
    }
    if (-not $httpsReady) { throw 'Service HTTPS de test indisponible.' }
    Write-Host 'HTTPS prêt.'
    $null = Invoke-DockerChecked @('exec',$app,'/app/heat-control','--healthcheck')
    $icons = @(Invoke-TestApi 'icons')
    if ($icons.Count -ne 6) { throw "Catalogue d’icônes incorrect." }
    foreach ($icon in $icons) {
        $svg = Invoke-WebRequest -Uri "$base/icons/$($icon.id).svg" -WebSession $webSession -SkipCertificateCheck -TimeoutSec 5
        if ($svg.StatusCode -ne 200 -or $svg.Content -notmatch '<svg') { throw "Icône inaccessible : $($icon.id)" }
    }
    Write-Host 'Contrôle HTTPS réussi.'
    $handler = [Net.Http.HttpClientHandler]::new()
    $handler.UseProxy = $false
    $handler.ServerCertificateCustomValidationCallback = [Net.Http.HttpClientHandler]::DangerousAcceptAnyServerCertificateValidator
    $client = [Net.Http.HttpClient]::new($handler)
    $client.Timeout = [TimeSpan]::FromSeconds(10)
    try {
        $unauth = $client.GetAsync("$base/api/lorawan/status").GetAwaiter().GetResult()
        if ([int]$unauth.StatusCode -ne 401) { throw 'Authentification HTTPS absente.' }
        $unauth.Dispose()
        $page = $client.GetAsync("$base/").GetAwaiter().GetResult()
        $content = $page.Content.ReadAsStringAsync().GetAwaiter().GetResult()
        if ([int]$page.StatusCode -ne 200 -or $content -notmatch 'Heat Control') { throw 'Interface web inaccessible.' }
        $page.Dispose()
        foreach ($menuIcon in @('history', 'devices', 'export', 'administration', 'logout')) {
            $asset = $client.GetAsync("$base/menu-icons/$menuIcon.svg").GetAwaiter().GetResult()
            try {
                $svgContent = $asset.Content.ReadAsStringAsync().GetAwaiter().GetResult()
                if ([int]$asset.StatusCode -ne 200 -or $svgContent -notmatch '<svg' -or
                    $asset.Content.Headers.ContentType.MediaType -ne 'image/svg+xml') {
                    throw "Icône du menu inaccessible : $menuIcon"
                }
            } finally { $asset.Dispose() }
        }
        foreach ($interfaceIcon in @('select-all', 'deselect-all')) {
            $asset = $client.GetAsync("$base/interface-icon/$interfaceIcon.svg").GetAwaiter().GetResult()
            try {
                if ([int]$asset.StatusCode -ne 200 -or $asset.Content.Headers.ContentType.MediaType -ne 'image/svg+xml') {
                    throw "Icône d’interface inaccessible : $interfaceIcon"
                }
            } finally { $asset.Dispose() }
        }
        # Every script and stylesheet referenced by the login page must be public.
        $assets = [regex]::Matches($content, '(?:src|href)="/([^"]+\.(?:js|css))"')
        if ($assets.Count -eq 0) { throw 'Aucune ressource web détectée dans la page.' }
        foreach ($match in $assets) {
            $name = $match.Groups[1].Value
            $type = if ($name.EndsWith('.js')) { 'application/javascript' } else { 'text/css' }
            $asset = $client.GetAsync("$base/$name").GetAwaiter().GetResult()
            try {
                if ([int]$asset.StatusCode -ne 200 -or $asset.Content.Headers.ContentType.MediaType -ne $type) {
                    throw "Ressource web inaccessible sans connexion : $name"
                }
            } finally { $asset.Dispose() }
        }
    } finally { $client.Dispose(); $handler.Dispose() }
    Write-Host 'Authentification et page vérifiées.'
    $null = Invoke-TestApi 'lorawan/settings' 'PUT' @{
        host = $broker; port = 1883; username = ''; password = ''; topic = 'application/+/device/+/event/up'
    }
    $null = Invoke-TestApi 'lorawan/devices' 'PUT' @{
        sensorId = 'l:a840411e1e5b6cb1'; name = 'Sonde de test'; profile = 'LHT52'; enabled = $true; color = '#176b87'
    }
    $ready = $false
    for ($i=0; $i -lt 30; $i++) {
        Start-Sleep -Milliseconds 500
        if ((Invoke-TestApi 'lorawan/status').connected) { $ready = $true; break }
    }
    if (-not $ready) { throw 'Connexion MQTT de test impossible.' }
    Write-Host 'Connexion MQTT prête.'
    $frame = '{"deviceInfo":{"devEui":"a840411e1e5b6cb1"},"object":{"TempC_SHT":21.4,"Hum_SHT":43.7,"PRS":1013}}'
    # Pass JSON through stdin to avoid platform-specific quoting of native arguments.
    $frame | & docker exec -i $broker mosquitto_pub -t 'application/test/device/a840411e1e5b6cb1/event/up' -s
    if ($LASTEXITCODE -ne 0) { throw 'Publication MQTT de test impossible.' }
    $rows = @()
    for ($i=0; $i -lt 20; $i++) {
        Start-Sleep -Milliseconds 500
        $rows = @(Invoke-TestApi 'measurements')
        if ($rows.Count -ge 3) { break }
    }
    if ($rows.Count -ne 3 -or -not ($rows | Where-Object { $_.type -eq 'TMP' -and $_.value -eq 21.4 })) {
        throw "Historisation MQTT incorrecte. Nombre=$($rows.Count), résultats=$($rows | ConvertTo-Json -Depth 10 -Compress)"
    }
    if (@(Invoke-TestApi 'measurements?limit=1').Count -ne 1 -or $rows[0].device_name -ne 'Sonde de test') {
        throw 'Noms ou limite des mesures incorrects.'
    }
    $filtered = @(Invoke-TestApi 'measurements?limit=1&code=TMP&device=l%3Aa840411e1e5b6cb1')
    if ($filtered.Count -ne 1 -or $filtered[0].type -ne 'TMP' -or $filtered[0].value -ne 21.4) {
        throw 'Filtrage des mesures récentes incorrect.'
    }
    $from = [DateTime]::UtcNow.AddHours(-24).ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
    $to = [DateTime]::UtcNow.AddSeconds(1).ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
    $seriesQuery = "series?code=TMP&from=$from&to=$to&interval=900&aggregation=average"
    $series = Invoke-TestApi $seriesQuery
    if ($series.series.Count -ne 1 -or $series.series[0].name -ne 'Sonde de test' -or
        $series.series[0].points[0].value -ne 21.4 -or $series.series[0].points[0].count -ne 1) { throw 'Série temporelle incorrecte.' }
    $null = Invoke-TestApi 'lorawan/devices' 'PUT' @{
        sensorId = 'l:a840411e1e5b6cb1'; name = 'Sonde renommée'; profile = 'LHT52'; enabled = $true; color = '#176b87'
    }
    $series = Invoke-TestApi $seriesQuery
    if ($series.series[0].name -ne 'Sonde renommée') { throw 'Nom de sonde non actualisé.' }
    # Unprefixed LoRaWAN routes have been removed.
    foreach ($oldPath in @('settings', 'status', 'devices', 'devices/deletion-info')) {
        $response = Invoke-WebRequest -Uri "$base/api/$oldPath" -WebSession $webSession -SkipCertificateCheck -SkipHttpErrorCheck
        if ([int]$response.StatusCode -ne 404) { throw "Ancienne route encore disponible : $oldPath" }
    }
    foreach ($oldPath in @('preview', 'devices/delete')) {
        $response = Invoke-WebRequest -Uri "$base/api/$oldPath" -Method POST -ContentType 'application/json' -Body '{}' -WebSession $webSession -SkipCertificateCheck -SkipHttpErrorCheck
        if ([int]$response.StatusCode -ne 404) { throw "Ancienne route encore disponible : $oldPath" }
    }
    $preview = @(Invoke-TestApi 'lorawan/preview' 'POST' @{
        frame = @{ object = @{ TempC_SHT = 19.5 } }
        mappings = @(@{path='/TempC_SHT'; code='TMP'})
    })
    if ($preview.Count -ne 1 -or $preview[0].value -ne 19.5) { throw 'Aperçu JSON incorrect.' }
    $zigbeePreview = @(Invoke-TestApi 'zigbee/preview' 'POST' @{
        frame = @{ temperature = 22.5; object = @{ temperature = 99 } }
        mappings = @(@{path='/temperature'; code='TMP'})
    })
    if ($zigbeePreview.Count -ne 1 -or $zigbeePreview[0].value -ne 22.5) { throw 'Aperçu Zigbee incorrect.' }
    $null = Invoke-TestApi 'quantities' 'PUT' @{ code = 'TMP'; label = 'Température'; unit = '°C'; icon = 'other'; display_min = -10; display_max = 40 }
    Write-Host 'Historisation vérifiée, redémarrage.'
    $null = Invoke-DockerChecked @('restart','--timeout','2',$app)
    Write-Host 'Conteneur redémarré.'
    $portLine = Invoke-DockerChecked @('port',$app,'4443/tcp')
    $port = [int]($portLine -split ':')[-1]
    $base = "https://127.0.0.1:$port"
    $persisted = $false
    for ($i=0; $i -lt 30; $i++) {
        Start-Sleep -Milliseconds 500
        try {
            $null = Invoke-TestApi 'login' 'POST' @{ username = 'admin'; password = $password }
            $rows = @(Invoke-TestApi 'measurements')
            if ($rows.Count -eq 3) { $persisted = $true; break }
        } catch { if ($i -eq 0) { Write-Host 'Attente du service après redémarrage.' } }
    }
    if (-not $persisted) { throw 'Persistance SQLite après redémarrage incorrecte.' }
    $quantities = @(Invoke-TestApi 'quantities')
    if (-not ($quantities | Where-Object { $_.code -eq 'TMP' -and $_.icon -eq 'other' -and $_.display_min -eq -10 -and $_.display_max -eq 40 })) {
        throw "Icône ou bornes d’affichage perdues après redémarrage."
    }
    $null = Invoke-TestApi 'zigbee/settings' 'PUT' @{
        host = $broker; port = 1883; username = ''; password = ''; topic = 'zigbee2mqtt'
    }
    $ready = $false
    for ($i=0; $i -lt 30; $i++) {
        Start-Sleep -Milliseconds 500
        if ((Invoke-TestApi 'zigbee/status').connected) { $ready = $true; break }
    }
    if (-not $ready) { throw 'Connexion MQTT Zigbee impossible.' }
    '[{"ieee_address":"0x00124b0000000001","friendly_name":"salon/sonde","type":"EndDevice"}]' |
        & docker exec -i $broker mosquitto_pub -r -t 'zigbee2mqtt/bridge/devices' -s
    if ($LASTEXITCODE -ne 0) { throw 'Publication de découverte impossible.' }
    $discovered = @()
    for ($i=0; $i -lt 20; $i++) {
        Start-Sleep -Milliseconds 500
        $discovered = @(Invoke-TestApi 'zigbee/discovered')
        if ($discovered.Count -eq 1) { break }
    }
    if ($discovered.Count -ne 1 -or $discovered[0].topic -ne 'salon/sonde') { throw 'Découverte Zigbee incorrecte.' }
    $null = Invoke-TestApi 'profiles' 'PUT' @{
        id = 'ZBTEST'; name = 'Profil Zigbee de test'; description = ''
        mappings = @(@{path='/temp'; code='TMP'})
    }
    $null = Invoke-TestApi 'zigbee/devices' 'PUT' @{
        sensorId = 'z:00124b0000000001'; name = 'Sonde Zigbee'; topic = 'salon/sonde'
        color = '#123abc'; enabled = $true; profile = 'ZBTEST'
    }
    # Changes to the shared profile must apply to the next message.
    $null = Invoke-TestApi 'profiles' 'PUT' @{
        id = 'ZBTEST'; name = 'Profil Zigbee de test'; description = ''
        mappings = @(@{path='/temperature'; code='TMP'})
    }
    '{"temperature":23.5,"battery":85}' | & docker exec -i $broker mosquitto_pub -t 'zigbee2mqtt/salon/sonde' -s
    if ($LASTEXITCODE -ne 0) { throw 'Publication Zigbee impossible.' }
    $mixed = @()
    for ($i=0; $i -lt 20; $i++) {
        Start-Sleep -Milliseconds 500
        $mixed = @(Invoke-TestApi 'measurements?limit=10&code=TMP')
        if ($mixed.Count -eq 2) { break }
    }
    if ($mixed.Count -ne 2 -or -not ($mixed | Where-Object { $_.sensorId -eq 'z:00124b0000000001' -and $_.value -eq 23.5 }) -or
        -not ($mixed | Where-Object { $_.sensorId -eq 'l:a840411e1e5b6cb1' })) {
        throw 'Historisation mixte LoRaWAN et Zigbee incorrecte.'
    }
    $statistics = Invoke-TestApi 'history/statistics'
    if ($statistics.total -ne 4 -or $statistics.lorawan.count -ne 3 -or $statistics.zigbee.count -ne 1 -or
        $statistics.zigbee.sensors[0].name -ne 'Sonde Zigbee') { throw 'Statistiques incorrectes.' }
    $to = [DateTime]::UtcNow.AddSeconds(1).ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
    $series = Invoke-TestApi "series?code=TMP&from=$from&to=$to&interval=900&aggregation=average"
    if ($series.series.Count -ne 2 -or -not ($series.series | Where-Object {
        $_.sensorId -eq 'z:00124b0000000001' -and $_.points[0].value -eq 23.5
    })) { throw 'Courbes mixtes incorrectes.' }
    $null = Invoke-DockerChecked @('restart','--timeout','2',$app)
    $portLine = Invoke-DockerChecked @('port',$app,'4443/tcp')
    $port = [int]($portLine -split ':')[-1]
    $base = "https://127.0.0.1:$port"
    $persisted = $false
    for ($i=0; $i -lt 30; $i++) {
        Start-Sleep -Milliseconds 500
        try {
            $null = Invoke-TestApi 'login' 'POST' @{ username = 'admin'; password = $password }
            if (@(Invoke-TestApi 'measurements?limit=10&code=TMP').Count -eq 2 -and
                (Invoke-TestApi 'zigbee/devices').profile -eq 'ZBTEST') { $persisted = $true; break }
        } catch { }
    }
    if (-not $persisted) { throw 'Persistance Zigbee incorrecte après redémarrage.' }
    Write-Host 'Découverte, MQTT et persistance Zigbee vérifiés avec LoRaWAN.'
    Write-Host 'Tests HTTPS, API, MQTT et persistance SQLite réussis.'
}
catch {
    Write-Host 'Journaux du service de test'
    & docker logs $app 2>&1 | Out-Host
    Write-Host 'Journaux du broker de test'
    & docker logs $broker 2>&1 | Out-Host
    throw
}
finally {
    # Only containers and network created with this run's unique identifiers are removed.
    & docker rm -f -v $app $broker 2>$null | Out-Null
    if ($networkCreated) { & docker network rm $network 2>$null | Out-Null }
}
