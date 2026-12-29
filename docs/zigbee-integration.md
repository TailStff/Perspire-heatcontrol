# Zigbee in Heat Control

Heat Control reads numeric measurements published by Zigbee2MQTT. Pair devices
in the Zigbee2MQTT interface first. Heat Control does not control pairing or
the coordinator. See [MQTT topics](https://www.zigbee2mqtt.io/guide/usage/mqtt_topics_and_messages.html)
and [exposes](https://www.zigbee2mqtt.io/guide/usage/exposes.html).

## Setup

1. In Administration → MQTT Zigbee, enter the broker address reachable from
   the Heat Control container, its credentials and the Zigbee2MQTT base topic
   (default `zigbee2mqtt`). The default broker is `127.0.0.1:1883`, suitable
   for the Dragino host-network deployment.
2. In Sondes → Sondes Zigbee, create a sensor. Select a discovered device
   from the retained `bridge/devices` message, or enter its IEEE address and
   friendly name (the topic relative to the base topic) manually.
3. Select a shared profile from Administration → Profils JSON. Create one
   there first if needed, with JSON Pointer mappings such as `/temperature`
   → `TMP` and `/humidity` → `HR`. Create quantities in Administration
   first. Set the curve color and enable history.
4. Select sensors and quantities in the dashboard or USB export as usual.

Zigbee2MQTT friendly names can contain slashes. If a name changes in
Zigbee2MQTT, update the topic in Heat Control. The IEEE address remains the
identity. Battery percentage and battery voltage are different quantities.
The default `BAT` quantity is voltage in V. Create a separate quantity with
unit % for battery percentage. Mappings preserve the numeric value as
published; there is no unit conversion. For example, map a voltage reported
in mV to a quantity in mV.

LoRaWAN and Zigbee use the same profile registry and JSON Pointer decoder.
LoRaWAN paths are relative to the ChirpStack `object` field. Zigbee paths
are relative to the root of the message published on the device topic.
Editing a profile affects all linked sensors on their next message.
Every Zigbee sensor must reference a shared JSON profile. Direct mappings on
sensors are rejected by the API and when restoring Zigbee configuration.

For accurate sampling, configure Zigbee2MQTT with `advanced.cache_state: false`
if supported by the installed version. Otherwise a message may include cached
values for attributes that did not just change. Retained state messages are
ignored on subscription to avoid recording old values as new measurements.

## Storage, export and backup

LoRaWAN uses `heat-control.sqlite.lorawan` and Zigbee uses
`heat-control.sqlite.zigbee` in the same persistent `/data` volume.
Each sidecar stores its protocol's settings, devices and history.
`heat-control.sqlite` holds the shared users, profiles and quantities.
New databases are initialized with the current schemas. Existing databases are
validated at startup and incompatible schemas are rejected without changing
their data. Back up the entire volume before upgrading.

API sensor IDs, filters, CSV exports and new backups use `l:00124b0000000001`
and `z:00124b0000000001` for LoRaWAN and Zigbee respectively. The API requires
the short prefix. Native DevEUI and IEEE addresses remain in SQLite and at the
MQTT protocol boundary. Only backup version 6 is supported.
The prefix distinguishes protocols while preserving all 64 address bits. No
generated identifier is assigned. The CSV retains its columns
`timestamp_utc;sensorId;sonde;code;valeur`.
Quantity labels and units come from the shared quantity registry.

Backup version 6 uses `sensorId` for both protocols and lorawan_ and zigbee_ prefixes for protocol-specific sections. Earlier versions are
rejected during inspection and restoration. Zigbee configurations containing inline mappings are rejected.
Restore quantities, profiles and Zigbee sensors before or together
with Zigbee history. Selecting history replaces
that source’s history. Configuration entries are merged by identifier.
Backups can contain credentials and password hashes. Keep them private.
The checksum detects corruption and does not encrypt or authenticate the file.
Zigbee2MQTT’s own network configuration and coordinator data must be backed
up separately from Heat Control.
