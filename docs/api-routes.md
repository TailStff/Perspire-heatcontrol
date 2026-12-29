# Protocol routes

The web interface uses explicit protocol prefixes for MQTT settings, status
and sensor management.

| Resource | LoRaWAN | Zigbee |
| --- | --- | --- |
| MQTT settings | `/api/lorawan/settings` | `/api/zigbee/settings` |
| MQTT status | `/api/lorawan/status` | `/api/zigbee/status` |
| Sensors | `/api/lorawan/devices` | `/api/zigbee/devices` |
| Delete sensor | `/api/lorawan/devices/delete` | `/api/zigbee/devices/delete` |
| Decode preview | `/api/lorawan/preview` | `/api/zigbee/preview` |

LoRaWAN also exposes `/api/lorawan/devices/deletion-info`. Zigbee exposes
`/api/zigbee/discovered` for the devices advertised by Zigbee2MQTT.
All sensor IDs use `l:<16 hex digits>` or `z:<16 hex digits>`.
Device updates and deletions use `sensorId`; deletion-info and measurement
filters also accept `sensorId` as described by their parameter names
(`sensorId` for deletion-info, repeated `device` for measurements and series).
Discovery returns `sensorId` and `topic`. Native addresses are confined to
protocol and storage boundaries.
Configuration writes require the current fields. Profiles include `description`
(an empty string is allowed), sensors include `color` and `enabled`, and
quantities include `icon`, `display_min` and `display_max` (use null for automatic
bounds). Omitted fields are rejected.
Preview accepts `frame` and `mappings`. LoRaWAN unwraps the ChirpStack
`object` field when present; Zigbee reads the message root.

The original unprefixed LoRaWAN paths `/api/settings`, `/api/status`,
`/api/devices`, `/api/devices/deletion-info`, `/api/devices/delete` and
`/api/preview` remain aliases for existing clients. New clients should use
the prefixed paths. Shared resources such as profiles, quantities, dashboard,
measurements, users, backups and USB retain their existing paths.
