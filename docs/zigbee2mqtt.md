# Zigbee2MQTT sur le Dragino

Zigbee2MQTT est installé dans un conteneur indépendant de Heat Control. Il utilise le broker MQTT existant et publie sur le préfixe `zigbee2mqtt`. L’interface web est disponible sur le port **4444** du Dragino. Cette installation ne modifie ni Heat Control ni ChirpStack.

## Prérequis

- Docker opérationnel sur le Dragino, accès SSH root et accès Internet pour télécharger l’image.
- Un coordinateur Zigbee compatible, connecté en USB ou accessible par TCP.
- Un broker MQTT accessible depuis le Dragino. Par défaut, le script utilise `mqtt://127.0.0.1:1883`.
- Le port 4444 doit être libre. Le conteneur utilise le réseau de l’hôte pour accéder au broker en boucle locale.

L’image officielle propose ARMv7, mais le support des images 32 bits est annoncé jusqu’en avril 2027. Voir la [documentation Docker de Zigbee2MQTT](https://www.zigbee2mqtt.io/information/docker.html). Vérifier aussi la mémoire disponible sur le Dragino avant l’installation.

## Diagnostic

Depuis PowerShell, dans le dossier `heat-control` :

```powershell
.\Install-Zigbee2MQTT-Dragino.ps1 -IP 192.168.10.129 -User root
```

Le diagnostic affiche les ports série détectés, les ressources et l’état du port 4444. Il ne modifie rien. Privilégier un chemin `/dev/serial/by-id/...` stable.

## Installation

Remplacer le chemin et le type d’adaptateur par ceux du coordinateur réel.

```powershell
.\Install-Zigbee2MQTT-Dragino.ps1 -IP 192.168.10.129 -User root `
  -Coordinator '/dev/serial/by-id/usb-COORDINATEUR' -Adapter zstack `
  -ListenAddress '192.168.10.129' -Install
```

Les types acceptés sont `zstack`, `ember`, `deconz`, `zigate` et `zboss`. `auto` laisse Zigbee2MQTT choisir. Pour un coordinateur réseau, utiliser par exemple `-Coordinator 'tcp://192.168.10.50:6638'` avec le type adapté. Voir les [paramètres des adaptateurs](https://www.zigbee2mqtt.io/guide/configuration/adapter-settings.html).

Le script crée les données dans `/opt/zigbee2mqtt/data`, avec un jeton d’accès web généré aléatoirement. Par défaut, `-ListenAddress` vaut `0.0.0.0` et écoute sur toutes les interfaces IPv4. Préférer l’adresse LAN du Dragino lorsque celle-ci est fixe. Le jeton est transmis en HTTP : limiter l’accès au réseau de confiance ou utiliser un tunnel SSH ou un proxy HTTPS.

Pour retrouver le jeton sur le Dragino :

```sh
grep 'auth_token:' /opt/zigbee2mqtt/data/configuration.yaml
```

Ouvrir `http://192.168.10.129:4444` depuis le réseau local. Le script ne modifie pas une configuration existante. Si le broker exige une authentification, ajouter `user` et `password` dans la section `mqtt` du fichier de configuration. Si le premier démarrage a échoué, relancer le script avec les mêmes paramètres après cette modification. Si le conteneur existe déjà, l’arrêter avant la modification et le redémarrer ensuite. Protéger ce fichier car il contient des secrets.

## Exploitation

```sh
docker logs --tail 100 zigbee2mqtt
docker stats --no-stream zigbee2mqtt
docker stop zigbee2mqtt
docker start zigbee2mqtt
```

Sauvegarder le dossier `/opt/zigbee2mqtt/data` avant toute mise à jour. Il contient la configuration et les données du réseau Zigbee. Le script installe l’image `ghcr.io/koenkk/zigbee2mqtt:latest` et laisse un conteneur existant géré par le script intact. Il n’effectue pas de mise à jour automatique. En cas d’échec au démarrage, le conteneur nouvellement créé est retiré et les données restent sur le disque.

La configuration MQTT est documentée dans les [instructions officielles](https://www.zigbee2mqtt.io/guide/configuration/mqtt.html). Le [guide Docker](https://www.zigbee2mqtt.io/guide/installation/02_docker.html) décrit également les montages et périphériques.
