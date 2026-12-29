# Heat Control 0.1

Service local C++17 d’historisation des mesures LoRaWAN et Zigbee2MQTT. Il reçoit les messages MQTT et écrit les mesures dans SQLite. Une interface HTTPS permet de gérer la configuration.

La configuration des sondes Zigbee, les identifiants, les sauvegardes et l’export sont décrits dans [zigbee-integration.md](docs/zigbee-integration.md). L’installation de Zigbee2MQTT est documentée dans [zigbee2mqtt.md](docs/zigbee2mqtt.md).

## Organisation des sources

| Fichiers | Responsabilité |
| --- | --- |
| `src/main.cpp` | Démarrage, arrêt et signaux du service |
| `src/mqtt.*` | Connexion MQTT, abonnement, reconnexion et état |
| `src/store.hpp` et `src/database/database.*` | Composition des dépôts et connexion SQLite |
| `src/catalog_repository.*` et `src/user_repository.*` | Profils, grandeurs et comptes |
| `src/lorawan/lorawan_repository.*`, `src/zigbee/zigbee_repository.*` | Configuration et sondes par protocole |
| `src/measurements/lorawan_measurement_store.*`, `src/measurements/measurement_rows.*` | Écriture LoRaWAN, lecture et export CSV communs |
| `src/backup/backup_format.*`, `src/backup/backup_validation.*`, `src/backup/backup_service.*` | Format, validation et restauration des sauvegardes |
| `src/decoder.*` | Décodage des champs JSON et correspondances |
| `src/ingestion.*` | Association des trames aux sondes et historisation |
| `src/http_server.*` | Serveur HTTPS et routes de l’API |
| `src/security.*` | Authentification et utilitaires liés aux fichiers protégés |
| `src/common.*` | Validation des identifiants et horodatage UTC |
| `web/core.js` | État partagé, appels API et notifications |
| `web/profiles.js`, `web/quantities.js` | Profils, correspondances et grandeurs |
| `web/lorawan-devices.js`, `web/zigbee-devices.js` | Gestion des sondes par protocole |
| `web/lorawan-mqtt.js`, `web/zigbee-mqtt.js` | Configuration et état MQTT par protocole |
| `web/devices-common.js`, `web/ui-components.js` | État partagé des sondes et composants visuels |
| `web/users.js`, `web/usb-export.js`, `web/backups.js` | Comptes, export USB et sauvegardes |
| `web/app.js` | Tableau de bord, navigation et démarrage |
| `tests/self_test.*` | Tests intégrés du stockage et du décodage |

La répartition détaillée des responsabilités est décrite en anglais dans [architecture.md](docs/architecture.md).
Les routes par protocole et les anciens alias LoRaWAN sont décrits dans [api-routes.md](docs/api-routes.md).

## Fonctionnement

Le filtre MQTT initial est `application/+/device/+/event/up`. Le service lit le DevEUI dans `deviceInfo.devEui` et les valeurs dans `object`. Seules les sondes enregistrées et actives sont historisées. Le profil LHT52 fourni associe `/TempC_SHT` à `TMP` et `/Hum_SHT` à `HR`.

Les chemins sont des JSON Pointer relatifs à `object`. Par exemple, `/environment/temperature` lit un champ imbriqué. Les valeurs doivent être numériques. Les clés directes de deux à quatre caractères alphanumériques majuscules sont également reconnues comme codes de grandeur. Les codes inconnus sont ignorés à la réception. Créez la grandeur dans **Administration → Grandeurs** avant de l’associer à un profil. Les mesures reçues avant sa création ne sont pas récupérées.

Chaque mesure contient l’heure UTC de réception, l’identifiant de sonde, le code et la valeur. Chaque uplink est historisé, même si sa valeur est inchangée. Les codes sont uniques et ne sont ni renommés ni supprimés par l’interface. Les libellés et unités sont modifiables.

Dans **Grandeurs**, créez une grandeur avec son code, son libellé et son unité, ou modifiez une grandeur existante. Une icône par défaut peut être associée à chaque code. Le catalogue fixe contient température, pression, qualité de l’air, humidité, tension batterie et divers. Les fichiers SVG se trouvent dans `web/icons` et le choix est conservé dans SQLite. La grandeur `BAT` utilise par défaut le volt (`V`). Les grandeurs existantes sont conservées lors de la mise à jour.

Dans **Profils JSON**, une description facultative peut être renseignée à la création ou à la modification du profil. Elle apparaît dans la liste des profils et reste indépendante des correspondances JSON.

Le volume `/data` contient trois bases SQLite. `heat-control.sqlite` conserve les utilisateurs, profils et grandeurs partagés. `heat-control.sqlite.lorawan` contient les paramètres MQTT, sondes et mesures LoRaWAN. `heat-control.sqlite.zigbee` contient les données Zigbee.

Les bases neuves sont initialisées au schéma courant. Les bases existantes sont validées au démarrage. Un schéma incompatible est refusé sans modification de ses données.

Sauvegardez le volume complet avant le déploiement. Seules les sauvegardes applicatives au format version 6 sont acceptées à la restauration.

Dans **Sondes**, le tableau LoRaWAN affiche le nom d’affichage, l’identifiant `l:`, le profil et l’état. Les sondes Zigbee utilisent le préfixe `z:`.

La couleur des courbes se règle dans la popup de chaque sonde. Elle est conservée dans SQLite et utilisée dans toutes les vues du tableau de bord.

## Comptes et accès

À la première ouverture de la base avec cette version, le compte `admin` est créé avec le mot de passe déjà présent dans `/data/admin-password`. Les données existantes sont conservées. Les mots de passe des comptes sont stockés sous forme de dérivés PBKDF2-SHA256 salés dans SQLite.

Le niveau **Administrateur** conserve l’accès à toutes les fonctions, y compris **Utilisateurs**. Cette page permet de créer, modifier, désactiver et supprimer des comptes. Un mot de passe comporte au minimum 10 caractères à la création. Le niveau **Utilisateur** accède aux courbes et à leurs filtres uniquement. Les droits sont contrôlés par l’API.

Les sessions expirent après huit heures et sont invalidées au redémarrage du service. Modifier un compte révoque ses sessions. Un administrateur ne peut pas désactiver ou rétrograder son propre compte. Le fichier `/data/admin-password` contient le mot de passe **initial** et ne suit pas les changements effectués dans la gestion des comptes.

En cas de perte du mot de passe administrateur, un accès Docker au Dragino permet de réinitialiser le compte `admin`. Depuis un shell Bash sur le Dragino

```bash
read -r -s -p 'Nouveau mot de passe : ' nouveau
echo
if printf '%s\n' "$nouveau" | docker exec -i heat-control /app/heat-control --reset-admin-password; then
  docker restart heat-control
fi
unset nouveau
```

Le redémarrage invalide les sessions encore ouvertes.

Dans **Mesures**, les filtres sélectionnent les grandeurs et les sondes du tableau de bord. Les dates affichées et les périodes personnalisées utilisent la locale et le fuseau horaire du navigateur. Les dates échangées avec l’API restent en UTC. La granularité est automatique ou choisie, et l’agrégation peut être la moyenne, le minimum ou le maximum. Le survol affiche la valeur agrégée et le nombre de mesures de l’intervalle. Le mode « Courbes Bézier » interpole les points affichés. La continuité utilise les heures des mesures aux limites des intervalles. En vue 24 heures, un écart de 4 heures au maximum est relié. Pour les autres périodes, le seuil est le plus grand de 4 heures et de trois fois l’espacement habituel estimé ou l’intervalle d’agrégation.

Pour les autres périodes, l’espacement habituel est estimé à partir d’au moins quatre points affichés. Avec moins de points, le seuil repose sur les 4 heures et la granularité choisie.

La période globale définit la période de référence. Chaque vue de grandeur affiche un aperçu de cette période et deux poignées pour choisir le début et la fin de la fenêtre détaillée. Les courbes d’une même vue restent synchronisées. La zone sélectionnée peut aussi être déplacée en la faisant glisser. Les données détaillées sont chargées au relâchement. Le rafraîchissement conserve une fenêtre affinée. **Toute la période** rétablit la référence et reprend le défilement en temps réel pour les périodes relatives. Modifier la période globale réinitialise les fenêtres de toutes les vues. Le tableau des dix dernières mesures reste indépendant de cette navigation.

### Interrogation des mesures

Lorsqu’une période se situe entièrement entre deux mesures, une série peut avoir `points: []` et contenir `previous` et `next`. Le graphique raccorde ces voisins si leur écart respecte la règle de continuité. Les valeurs interpolées ne sont pas ajoutées aux mesures enregistrées.

Le tableau des 10 dernières mesures suit les sélections de grandeurs et de sondes. L’API `GET /api/measurements` accepte les paramètres répétables `code` et `device`, ainsi que `limit` (1 à 100). Les filtres sont appliqués avant la limite. Sans filtre, l’API retourne les dernières mesures de toutes les sondes.

`GET /api/series` nécessite une session administrateur ou utilisateur. Les paramètres `code`, `from`, `to`, `interval` et `aggregation` sont obligatoires. Le paramètre `device` est répétable et sélectionne les identifiants `sensorId` des sondes. En son absence, toutes les sondes sont interrogées.

```http
GET /api/series?code=TMP&from=2026-12-01T10:00:00Z&to=2026-12-01T11:00:00Z&interval=900&aggregation=average&device=l%3Aa840411e1e5b6cb1
```

Les dates doivent être en UTC avec le suffixe `Z`, avec zéro à trois décimales de seconde. La borne `from` est incluse et `to` exclue. Les intervalles, exprimés en secondes entières positives, commencent à `from`. Le dernier peut être incomplet. Les fonctions acceptées sont `average` (moyenne arithmétique), `min` et `max`. Les intervalles vides sont omis. Chaque point indique `first_sample` et `last_sample`, les heures des première et dernière mesures de son intervalle. Chaque série retournée contient `previous` et `next`, les mesures brutes immédiatement avant `from` et à partir de `to`, ou `null`. Elles permettent de raccorder les bords lorsque l’écart reste acceptable. Heat Control arrête le tracé à la dernière mesure disponible en l’absence de mesure suivante. Les valeurs agrégées et leurs bornes restent inchangées.

```json
{
  "code": "TMP",
  "from": "2026-12-01T10:00:00.000Z",
  "to": "2026-12-01T11:00:00.000Z",
  "interval": 900,
  "aggregation": "average",
  "series": [
    {
      "sensorId": "l:a840411e1e5b6cb1",
      "name": "Salon",
      "points": [{"timestamp": "2026-12-01T10:00:00.000Z", "first_sample": "2026-12-01T10:02:00.000Z", "last_sample": "2026-12-01T10:14:00.000Z", "value": 21.4, "count": 5}],
      "previous": {"timestamp": "2026-12-01T09:55:00.000Z", "value": 21.2, "count": 1},
      "next": null
    }
  ]
}
```

Une requête accepte au maximum 1 000 intervalles par série, 500 filtres de sondes et 100 000 points retournés au total. Les paramètres invalides ou limites dépassées produisent une réponse HTTP 400. Une interrogation SQLite interrompue après environ 10 secondes produit une réponse 503. Le paramètre historique `hours` a été remplacé par `from` et `to`. L’agrégation est calculée à la lecture sans modifier les mesures enregistrées.

Dans **Grandeurs**, les champs « Minimum affiché » et « Maximum affiché » règlent l’échelle verticale de chaque courbe, dans l’unité de la grandeur. Chaque champ vide reste automatique. Les mesures hors plage restent en base et dans les exports.

## Construction et test sur le PC

Prérequis Windows

- Docker Desktop en mode conteneurs Linux
- PowerShell 7
- Pour le déploiement, les commandes OpenSSH `ssh` et `scp`, ainsi qu’un accès SSH autorisé au Dragino

Depuis PowerShell, dans ce dossier

```powershell
cd "D:\TerraSync\Projets Visual Studio\Perspire\perspire-docker\heat-control"
docker build -t heat-control:0.1 .
pwsh -NoProfile -File .\Test-Local.ps1
```

Le test crée un réseau Docker et deux conteneurs temporaires. Il publie une trame simulée et vérifie l’API HTTPS, le décodage et l’historisation. Il supprime ses ressources à la fin. Il peut télécharger l’image `eclipse-mosquitto:2`.

Pour ouvrir une instance locale manuellement sur Windows

```powershell
docker run -d --name heat-control-local -p 127.0.0.1:4443:4443 --mount source=heat-control-local-data,target=/data heat-control:0.1
docker exec heat-control-local cat /data/admin-password
```

Ouvrir `https://localhost:4443` avec l’utilisateur `admin` et le mot de passe initial. Le certificat est autosigné. Pour joindre un broker exécuté sur le PC depuis Docker Desktop, essayer l’hôte `host.docker.internal` si le broker accepte cette connexion. Pour un broker distant, saisir son adresse réseau.

## Déploiement sur le Dragino

Si Docker est absent, vérifier d’abord les prérequis sans modifier le Dragino

```powershell
pwsh -NoProfile -File .\Check-Docker-Prerequisites.ps1 -IP 192.168.10.129 -User root
```

Le diagnostic affiche les ressources, les informations du noyau et une simulation APT de `docker.io`. Il ne lance pas de mise à jour des paquets et n’installe rien. Examiner le résultat avant d’installer Docker sur une passerelle en service.

Pour préparer le plan avec les index Ubuntu Jammy armhf, utiliser

```powershell
pwsh -NoProfile -File .\Install-Docker-Dragino.ps1 -IP 192.168.10.129 -User root
```

Le script télécharge des index signés dans un répertoire temporaire sous `/var/tmp`, simule l’installation, puis supprime ce répertoire. Il exige le trousseau Ubuntu déjà présent sur la passerelle. Il ne modifie pas les sources APT permanentes. Sur ce firmware Dragino, les paquets Ubuntu peuvent avoir des dépendances différentes de celles du constructeur.

Après examen du plan et sauvegarde de la configuration de la passerelle, `-Install` relance la simulation puis installe `docker.io` si aucune suppression, mise à niveau ou modification de noyau n’est prévue. L’installation peut démarrer Docker et modifier les règles réseau et de transfert IP. Prévoir une fenêtre de maintenance. Les sources temporaires ne fourniront pas de mises à jour automatiques à Docker. Vérifier ensuite `docker info` et le fonctionnement réseau de la passerelle.

Le script détecte l’architecture par SSH et construit l’image avec Docker Buildx. Les cibles prévues sont ARM64, ARMv7 et AMD64. Une architecture différente arrête le script. Le Dragino doit disposer de Docker, de `base64`, de `sha256sum`, de systemd, de Python 3, de `mount`, `umount` et `blkid`. Le déploiement avec export USB requiert un accès SSH root pour installer le service hôte. Une connexion SSH par clé est pratique pour les appels successifs.

### 1. Diagnostic

```powershell
$ipDragino = Read-Host "Adresse IP du Dragino"
$login = Read-Host "Utilisateur SSH"
pwsh -NoProfile -File .\Deploy-Dragino.ps1 -IP $ipDragino -User $login
```

Cette commande affiche l’architecture, l’espace disque, la mémoire, les conteneurs concernés et les ports 1883 et 4443 lorsque `ss` ou `netstat` est disponible. Elle ne modifie pas le Dragino.

### 2. Installation ou mise à jour

```powershell
pwsh -NoProfile -File .\Deploy-Dragino.ps1 -IP $ipDragino -User $login -Deploy
```

Le script construit l’image pour l’architecture détectée, la transfère par SCP, vérifie son SHA-256 et la charge dans Docker. Il installe également le service systemd `heat-control-usb`, puis démarre Heat Control en réseau hôte avec le volume persistant `heat-control-data`. Le broker Mosquitto existant reste inchangé.

En mise à jour, le script conserve l’ancien conteneur arrêté sous un nom `heat-control-backup-…`. Si le nouveau conteneur échoue au contrôle de démarrage, le script tente de restaurer l’ancien. Un conteneur nommé `heat-control` sans l’étiquette `org.perspire.service=heat-control` bloque la mise à jour automatique pour éviter de remplacer un service inconnu.

### 3. Première configuration

Ouvrir `https://ADRESSE_DU_DRAGINO:4443`. Le certificat autosigné déclenche un avertissement du navigateur. Vérifier l’adresse du Dragino avant de l’accepter. Pour lire le mot de passe administrateur

```powershell
ssh "$login@$ipDragino" "docker exec heat-control cat /data/admin-password"
```

Dans **MQTT**, conserver `127.0.0.1:1883` si Mosquitto écoute localement sur le Dragino. Dans **Sondes**, ajouter l’identifiant et choisir son profil. Pour la LHT52 déjà identifiée, saisir `l:a840411e1e5b6cb1`. À la prochaine trame, vérifier **Mesures**.

## Export USB hors ligne

Ouvrir **Export USB** depuis un appareil connecté au réseau local du Dragino. La liste des supports est actualisée toutes les trois secondes. Choisir la clé si plusieurs supports sont présents, sélectionner les grandeurs et les sondes, puis lancer l’export.

Le fichier CSV contient tout l’historique de la sélection au moment de la lecture. Il est créé dans `heat-control-exports`, avec un nom unique. Le format utilise UTF-8 avec BOM, le séparateur point-virgule et la virgule décimale. Les cellules textuelles susceptibles d’être interprétées comme des formules sont protégées.

Les colonnes sont `timestamp_utc;sensorId;sonde;code;valeur`. Le champ `sensorId` utilise `l:0123456789abcdef` pour LoRaWAN et `z:0123456789abcdef` pour Zigbee. Le libellé et l’unité de la grandeur sont à retrouver à partir de `code`.

Le service monte à la demande les partitions USB en FAT, exFAT ou ext2/3/4 si le noyau du Dragino prend leur format en charge. Il ne formate aucune clé. Après l’export, utiliser **Éjecter** pour démonter une clé montée par Heat Control. Pour une clé déjà montée par le système, utiliser la procédure d’éjection du système. Attendre la confirmation avant de retirer la clé.

Le conteneur communique avec le service hôte par un socket Unix local. Le montage des supports reste sur l’hôte. L’export fonctionne sans Internet. La configuration du point d’accès Wi-Fi du Dragino reste indépendante de Heat Control.

Avec Compose sur un hôte Linux où le service USB est déjà installé, ajouter le fichier de surcharge

```sh
docker compose -f compose.yaml -f compose.usb.yaml up -d --build
```

Sans le service hôte et son socket, la page indique que le service USB est indisponible. Les tests de l’export utilisent un support simulé. Le montage physique doit être vérifié sur le Dragino avec une clé compatible.

Les tests du service USB peuvent être exécutés sur le PC après la construction de l’image principale

```powershell
docker build -f tests/Dockerfile.usb-test .
docker build -t heat-control-usb-test:local -f tests/Dockerfile.usb-integration .
docker run --rm --network none heat-control-usb-test:local
```

## Données et exploitation

La base, le certificat et le mot de passe sont stockés dans le volume `heat-control-data`. Ne pas supprimer ce volume lors d’une mise à jour. Pour sauvegarder une copie cohérente, arrêter le conteneur avant d’archiver le volume et le redémarrer ensuite. L’archive contient des secrets et doit être protégée.

Sur le Dragino, depuis un répertoire privé disposant d’assez d’espace

```sh
docker stop heat-control
docker run --rm -v heat-control-data:/data:ro -v "$PWD":/backup debian:bookworm-slim tar -czf "/backup/heat-control-$(date -u +%Y%m%dT%H%M%SZ).tar.gz" -C /data .
docker start heat-control
```

En cas d’échec de la sauvegarde, redémarrer le service avec `docker start heat-control`. Les journaux sont disponibles avec `docker logs heat-control`. Pour une installation sur Linux avec Compose, `docker compose up -d --build` utilise le même réseau hôte et un volume nommé par le projet Compose. Éviter de mélanger cette méthode et le script de déploiement pour une même instance.

Le port 4443 doit rester accessible uniquement depuis un réseau de confiance ou un VPN. Le client MQTT de cette version utilise une connexion TCP sans TLS. Ne pas exposer le broker sur Internet. La rétention automatique n’est pas encore implémentée.
## Zigbee2MQTT

L’installation indépendante de Zigbee2MQTT sur le Dragino est décrite dans [docs/zigbee2mqtt.md](docs/zigbee2mqtt.md).

