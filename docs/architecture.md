# C++ responsibilities

## Storage

`Store` owns the shared, LoRaWAN and Zigbee databases and exposes repositories. It controls their lifetime and does not implement SQL operations. The shared database contains users, profiles and quantities. The `.lorawan` and `.zigbee` sidecars contain each protocol's settings, devices and measurements.

| Component | Responsibility |
| --- | --- |
| `Database` | Own the SQLite connection, initialize and validate the schema, and provide the shared mutex. |
| `CatalogRepository` | Read, validate and update profiles and quantities shared by both protocols. |
| `LoraWanRepository` | Manage LoRaWAN settings and devices in the LoRaWAN database. |
| `ZigbeeRepository` | Manage Zigbee settings, devices and measurement writes in the Zigbee database. |
| `UserRepository` | Persist accounts and enforce account integrity rules, including keeping an active administrator. |
| `LoraWanMeasurementStore` | Record decoded LoRaWAN measurements. |
| `measurement_rows` | Read recent rows and stream the common CSV format from either protocol database. |
| `MeasurementRepository` | Execute time-range aggregation queries using a separate read-only connection. |

Repository operations lock the corresponding database mutex while using the connection. Profile and quantity references across databases are validated by the application because SQLite foreign keys cannot cross database files. Each protocol enforces its local measurement-to-device foreign key. CSV exports and aggregation queries use separate read-only connections. The databases and repositories must outlive their callers.

New databases are initialized with the current schema. Existing databases are validated at startup and incompatible schemas are rejected without changing their data. Normal connections use WAL.

Device deletion checks the measurement count inside a write transaction. Devices with history require explicit permission to delete their measurements. The device and its history are then removed atomically. Disabling a device keeps its history available.

## Sensor models

`Sensor` owns the shared name, color and enabled state and provides the
polymorphic identifier, source and dashboard representation. `LoraWanSensor`
adds the DevEUI and JSON profile. `ZigbeeSensor` adds the IEEE address,
friendly topic and a shared profile reference. Each repository retains its existing
storage format. `Store::sensors()` returns both types through the common
interface for the dashboard. Both protocols use the same profile registry and
JSON Pointer decoder. Zigbee profile references are stored as a JSON object in
the existing mappings column. Inline mapping arrays are rejected.
Public IDs use `l:<16 lowercase hex digits>` or `z:<16 lowercase hex digits>`.
Native addresses are translated at protocol and storage boundaries.

## Services

`Auth` manages sessions, login throttling and account operations through `UserRepository`. Password hashing lives in `security.*`. `MqttService` owns the shared connection and worker behavior. Its LoRaWAN and Zigbee derived classes specialize subscriptions and ingestion. `ingest_frame` handles LoRaWAN; Zigbee resolves the configured topic to an IEEE address. `decode_object` maps JSON fields to numeric values. `MeasurementQueryService` validates query limits and combines the two sources. `SensorMeasurements` combines recent rows and streams a common CSV format.

`HttpServer` owns the HTTPS server and wires its components together. `HttpAccess` applies request access rules and registers session routes. `http/resource_routes.*` registers account and configuration endpoints, and `http/measurement_routes.*` handles series queries. Static assets, status, recent measurements and USB endpoints are registered by the server. The USB adapter communicates with the host helper and streams CSV data from `SensorMeasurements`.

`main.cpp` handles command-line modes, startup and shutdown. It owns the lifetime of the store, MQTT service and HTTP server. The schemas are checked when the store opens.

## Backups

`BackupService` coordinates database readers and restoration. `backup_format` owns the archive layout, manifest, checksum and streaming format. `backup_validation` checks application rules and references during restoration. Each database has its own read snapshot; snapshots across databases are not established atomically. The archive is written to a private temporary JSON Lines file. The first line is a versioned manifest with section counts and a UTC creation time. Records follow in dependency order, and the final line contains a SHA-256 checksum of the preceding lines, including their line endings. The checksum detects corruption and does not authenticate or encrypt the file.

The HTTP routes stream uploads and downloads through temporary files. Files are limited to 512 MiB and available disk space, with 32 MiB reserved. Temporary files are removed when the request or download finishes. Backups can contain MQTT credentials and password hashes and must be stored securely.

Restoration validates the archive before applying selected sections in one write transaction. The LoRaWAN and Zigbee databases are attached when their sections are restored. Configuration rows are merged by identifier. Selecting a history section replaces that source’s measurements. Referenced profiles, devices and quantities must exist or be included in the restore. The acting administrator must remain active. Restoring users invalidates all sessions, and restoring MQTT settings reconnects the corresponding client. Only backup version 6 is accepted. Protocol-specific sections use the lorawan_ and zigbee_ prefixes. SQLite WAL does not guarantee atomic recovery across attached databases after a host crash.

## Helpers

`common.*` groups shared JSON types, identifier validation, UTC timestamps and file reading. `http/http_utils.hpp` contains JSON response and parameter helpers. `database/sqlite_statement.hpp` and `database/sqlite_reader.*` contain reusable SQLite utilities. Helpers used by a single component, such as CSV escaping or device color selection, remain private to that component.
