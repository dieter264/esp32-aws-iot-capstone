# ESP32 AWS IoT Capstone

This project is an ESP32-S3 / ESP-IDF C++ capstone firmware project for an IoT sensor node.

The firmware combines Wi-Fi provisioning, HTTPS-based configuration, configurable sensor management, SNTP time synchronization, MQTT publishing over TLS, and HTTPS OTA firmware updates. It supports BME280, DS18B20, and TL136 water-level sensors over I2C, 1-Wire, and Modbus RTU/RS-485 buses.

The project is intentionally structured as a set of small ESP-IDF components with clear responsibilities and event-based interaction.

The firmware supports MQTT over TLS with optional client-certificate authentication, selected by **Enable MQTT mutual TLS** in `idf.py menuconfig`; see [MQTT test setup](#8-mqtt-test-setup).

## 1. Overview

The ESP32 starts in a mode that provides a SoftAP and an HTTPS configuration page.  
The configuration page is used to provision Wi-Fi STA credentials and runtime settings for the sensors, SNTP, MQTT, and OTA functionality.

In v0.5, the default configuration URL is `https://esp32-cistern-monitor.local/config`. The HTTPS component owns the mDNS responder and advertises its configured listening port as `_https._tcp`. Hostname and port are build-time settings.

After Wi-Fi STA connectivity is available, the device can synchronize time using SNTP, publish enabled sensor values via MQTT over TLS, and download OTA firmware updates from a local or remote HTTPS server.

The main runtime concept is event-based interaction between components:

```text
Wi-Fi events
- update runtime status
- trigger SNTP and MQTT connection handling

Sensor sample events
- update the BME280, DS18B20, or TL136 status domain
- trigger MQTT publishing for that sensor

Config update events
- notify components that runtime configuration changed
- reconfigure enabled devices and their buses when required

OTA request events
- trigger HTTPS OTA update handling

Restart request events
- notify the supervisor to shut down components and restart the device
```

Shared runtime state is collected in the StateMachine component.  
Persistent configuration is stored in NVS by the ConfigStore component.

## 2. Hardware

The current test hardware is:

```text
ESP32-S3 N16R8 development board
- 16 MB flash
- 8 MB octal PSRAM

BME280 environmental sensor
- temperature
- pressure
- humidity
- I2C interface

DS18B20 digital temperature sensor
- temperature
- 1-Wire interface

TL136 water-level sensor with R4CVA02 analog converter
- 4-20 mA water-level measurement
- Modbus RTU over RS-485
```

Detailed hardware notes, wiring, pin layout, ESP-IDF target setup, and official hardware references are documented separately in [docs/HARDWARE.md](./docs/HARDWARE.md)


## 3. Architecture

The firmware is built as a C++ ESP-IDF application using multiple components.

The design goals are:

```text
clear component boundaries
event-based interaction
NVS-backed configuration
component-specific runtime status
TLS-only network communication for MQTT and OTA
simple local test setup for MQTT and OTA
```

The components do not directly control each other where this can be avoided.  
Instead, they exchange application events and read or update shared runtime status through the StateMachine.

Configuration is owned by ConfigStore and persisted in NVS.  
Runtime status is owned by StateMachine and separated into component-specific status domains.

## 4. Components

### app_cmn

Common project-wide definitions and helper types.

This component contains shared configuration structures, firmware metadata, common constants, and small utility functions used by other components.  
It is the lowest-level application component and should not depend on higher-level runtime components.

### app_resource_manager

Shared ESP-IDF resource initialization and lifecycle management.

This component initializes NVS flash, the TCP/IP network interface, and the default event loop used by the application.  
It provides a single owner for these shared platform resources and releases them during application shutdown.

### app_config_store

NVS-backed configuration storage.

This component owns the persistent application configuration and provides controlled access to the current configuration cache.  
Configuration updates are written to NVS and then propagated to interested components through application events.

### app_state_machine

Central runtime status and event coordination component.

The StateMachine stores component-specific runtime status, such as Wi-Fi, MQTT, SNTP, device availability, sensor data, and OTA status.
It provides thread-safe update and snapshot access and posts application events used to decouple components.

### app_device_manager

Runtime sensor and bus lifecycle management.

This component creates the buses and sensors selected in the persistent configuration. It monitors configuration changes, restarts affected devices when required, and reports which configured devices are active.

### app_wifi_manager

Wi-Fi SoftAP and STA management.

This component provides the provisioning access point and manages station-mode Wi-Fi connectivity.  
It updates Wi-Fi runtime status and posts events when network availability changes.

### app_https_server

HTTPS configuration and status web server.

This component serves the local configuration/status page over HTTPS.  
It accepts configuration updates, displays current runtime status, shows firmware metadata, and provides the user interface for triggering OTA updates and restarting the device.

Configuration, status, OTA, and restart endpoints require HTTPS Basic authentication. A password-only login page supplies credentials to the browser through a small `GET /login` request; successful authentication returns `200 OK` with an empty body. The browser then sends credentials automatically for protected requests.

Ordinary GET requests without credentials receive the login page. A request marked `X-ESP32-Login: 1` without credentials receives the `401 Unauthorized` Basic challenge. Action requests missing the required `Authorization` header receive `400 Bad Request`; invalid credentials receive `403 Forbidden`. Rejected requests stop before accessing protected data or performing the requested action.

It also owns mDNS hostname resolution and HTTPS service advertisement. The listening and advertised ports use the same menuconfig setting.

### app_i2c_bus

Shared I2C bus abstraction.

This component initializes and owns the ESP-IDF I2C bus used by sensor components.  
It provides a controlled access point for I2C devices and keeps bus setup separate from sensor driver logic.

### app_i2c_bme280

BME280 sensor component.

This component detects the BME280 sensor, periodically samples temperature, pressure, and humidity, and updates the BME280 runtime status.  
Each successful sample posts a BME280 data-ready event that can be consumed by MQTT publishing.

Sensor data validity and timestamp validity are intentionally separate.  
BME280 values are valid when the sensor read succeeds. The UTC sample timestamp is valid only when device time is synchronized.

### app_onewire_bus

Shared 1-Wire bus abstraction.

This component owns the ESP-IDF 1-Wire bus, discovers attached devices, and provides command, read, write, CRC, and device-availability operations for 1-Wire sensor components.

### app_onewire_ds18b20

DS18B20 temperature sensor component.

This component addresses a configured DS18B20 by its 64-bit ROM address, periodically measures temperature, updates runtime status, and posts a data-ready event after each measurement attempt.

### app_modbus_bus

Shared Modbus RTU master abstraction.

This component owns the UART and RS-485 Modbus master. It supports MAX485 transceivers with RTS direction control and MAX13487E transceivers with automatic direction control, and provides holding-register access for Modbus devices.

### app_modbus_tl136

TL136 water-level sensor component.

This component reads a TL136 4-20 mA sensor through an R4CVA02 Modbus analog-input converter. It applies the configured converter calibration, calculates water level from the configured full-scale range, updates runtime status, and posts data-ready events.

### app_sntp_client

SNTP time synchronization component.

This component synchronizes system time using DHCP-provided NTP servers, static NTP servers, or both.  
It tracks SNTP runtime state and exposes whether device time is valid for UTC sensor timestamps.

The component also handles stale-sync recovery after an initial successful synchronization.

### app_mqtt_client

MQTT publishing component.

This component manages the TLS MQTT client connection and publishes BME280, DS18B20, and TL136 sensor values after their data-ready events.
MQTT uses server certificate verification with a configured CA certificate.

MQTT publishing does not require a sensor's UTC timestamp to be valid.
If SNTP has not synchronized yet, payloads may contain valid sensor data with `sample_time_valid` set to `false`.

The default topics are:

```text
devices/001-esp32s3/01-bme280
devices/001-esp32s3/02-ds18b20
devices/001-esp32s3/03-tl136
```

### app_ota_manager

HTTPS OTA update component.

This component performs firmware updates by downloading a new application image from a configured HTTPS URL.  
It verifies the TLS server certificate using the configured OTA server certificate and switches to the new OTA partition after a successful update.

## 5. SDK configuration

Chapters 5 and 6 describe the default build **without Secure Boot, Flash Encryption, or NVS Encryption**. The project uses [sdkconfig.defaults](./sdkconfig.defaults) for the ESP32-S3 N16R8 board settings. ESP-IDF defaults leave these security features and application signing disabled. HTTPS and MQTT/OTA TLS certificate verification remain enabled.

No manual SDK menuconfig changes are required for this default build. For the build with hardware security, follow [ESP32-S3 Hardware Security](./docs/ESP32-S3_HARDWARE_SECURITY.md), which adds the security settings and provisioning steps to this baseline.

The most relevant settings are:

```text
ESP32-S3 target
16 MB flash size
custom partition table
partition table offset 0xb000 (44 KB)
OTA-capable partition layout
octal 80 MHz PSRAM
Secure Boot, application signing, Flash Encryption, and NVS Encryption disabled
DHCP-provided NTP server support
SNTP server count set to 3
development log level
application-wide log-level control
```

Before configuring the target or running the setup flow below, activate the ESP-IDF v6.1 environment and [create the HTTPS certificate and key (section 6.1)](#https-certificate). CMake requires those files even when setting the target for the first time.

All necessary project defaults are kept in:

```text
sdkconfig.defaults
```

This makes the project easier to reproduce on a fresh checkout.

The generated `sdkconfig` file is local build output and may contain machine-specific or temporary settings. Existing values in that file take precedence over `sdkconfig.defaults`; `idf.py reconfigure` does not reset a previously configured secure build to this baseline. Use `idf.py menuconfig` to inspect or change an existing configuration.

The partition table is configured for 16 MB flash and OTA testing.  
The application uses a factory partition and OTA application partitions so that firmware updates can be downloaded, verified, and activated.

In [partitions.csv](./partitions.csv), explicit offsets use hexadecimal to match build output and boot logs. Blank offsets are assigned automatically; sizes use `K` and `M` units.

PSRAM is enabled because the firmware uses several memory-intensive components, including HTTPS, OTA, MQTT/TLS, and the configuration web interface.

SNTP DHCP NTP support is enabled so the firmware can use NTP servers provided by the local router in addition to statically configured NTP servers.

Project-specific `menuconfig` options provide the HTTPS hostname and port, component log-level overrides, initial sensor enablement, sensor defaults, and I2C, 1-Wire, and Modbus bus settings.

Under **Application Configuration**, `CONFIG_APP_GLOBAL_LOG_LEVEL` supplies the level for application components whose override is `-1`. An explicit component override from `0` to `5` takes precedence. This setting applies to application tags, including `main`; ESP-IDF and third-party libraries use the SDK logging settings. For example, set `CONFIG_LOG_DEFAULT_LEVEL=3` for quiet SDK/library logs and `CONFIG_APP_GLOBAL_LOG_LEVEL=4` for application Debug logs. Keep `CONFIG_LOG_MAXIMUM_LEVEL` at least as high as the most detailed level you want to use (`4` for Debug or `5` for Verbose).

## 6. Build and flash

The project uses ESP-IDF v6.1 and targets ESP32-S3.

<a id="https-certificate" name="https-certificate"></a>

### 6.1 Create the device's HTTPS certificate

The ESP32's configuration server embeds a certificate and private key at build time. For the default development setup, create a minimal self-signed certificate once from the project root:

```bash
mkdir -p components/app_https_server/certs
openssl req -x509 -newkey rsa:2048 -days 3650 -nodes \
  -keyout components/app_https_server/certs/server.key \
  -out components/app_https_server/certs/server.crt \
  -subj "/CN=esp32-config"
chmod 600 components/app_https_server/certs/server.key
```

Reuse existing files for later builds; running this command again replaces them. These development credentials are ignored by Git and must not be committed. This pair belongs to the ESP32's HTTPS configuration server; the MQTT broker and OTA test server use their own certificates, described in their setup guides.

This certificate is sufficient to run HTTPS and access the server through its mDNS hostname. The browser will show a certificate warning in this basic development setup. mDNS itself does not require a SAN or a certificate change when the hostname changes.

For certificate-validated HTTPS access and protection against an impersonating replacement board, follow [HTTPS Server Identity](./docs/HTTPS_SERVER_IDENTITY.md). That setup requires a SAN matching the hostname or IP used in the URL and client trust in the intended certificate or issuing CA. It applies to builds with or without hardware security.

The private CA setup is documented in [Shared Local Certificate Authority](./docs/CA.md). Create it once and reuse it to sign separate server certificates for the ESP32 HTTPS server and the local Mosquitto test broker.

### 6.2 Build and flash

The standard workflow below uses the build without hardware security configured in chapter 5. To enable Secure Boot v2, Release-mode Flash Encryption, and NVS Encryption, follow [ESP32-S3 Hardware Security](./docs/ESP32-S3_HARDWARE_SECURITY.md) before flashing. The same partition table supports both SDK configurations.

Typical build command from the project root:

```bash
idf.py build
```

In addition to the normal build output, the completed build copies the application image to:

```text
build/firmware-v0.5.bin
```

Filenames use `v` followed by `FIRMWARE_VERSION` from [firmware.hpp](./components/app_cmn/include/app/cfg/firmware.hpp).

If `ota-server/bin/` exists, the same versioned image is copied there for OTA testing.

Typical flash and monitor command:

```bash
idf.py flash monitor
```

The partition table uses 4 MiB factory and OTA application slots. Devices running v0.1 or v0.3 need a full USB flash to adopt the v0.4 layout: the partition table and NVS offsets changed, even for boards already using 4 MiB application slots. An application-only OTA update cannot perform this migration. Record existing configuration before flashing and reprovision it afterwards; see [OTA server README, section 5, “Migrating to v0.4”](./ota-server/README.md#migration-v04). For hardware security provisioning, follow the security guide from a fresh, flash-erased board.

v0.5 retains the v0.4 partition layout and persisted configuration format. Devices already running v0.4 can use the existing OTA workflow, retaining their hardware-security settings and signing keys where enabled. Certificate-validated hostname access also requires a device HTTPS certificate covering the configured `.local` hostname; see [OTA server README, section 5, “Migrating to v0.5”](./ota-server/README.md#migration-v05).

Firmware metadata is embedded into the application and displayed on the HTTPS status/configuration page.

The metadata includes:

```text
firmware version
build date/time
IDF target
ESP-IDF version
```

## 7. Runtime configuration

Runtime configuration is performed through the ESP32 HTTPS configuration page.

After flashing and starting the ESP32:

1. Connect your computer or phone to the Wi-Fi network `esp-ssid` using the password `password$1`.
2. Open `https://esp32-cistern-monitor.local/config` in a web browser. The minimal self-signed certificate from section 6.1 produces a browser warning; the basic development workflow proceeds through that warning.
3. Enter the password `password$1` in the device's login dialog. No username is needed. The browser manages the Basic authentication credentials after login, including across page navigation and refreshes.

Use your configured hostname if different. The client must support `.local` mDNS resolution. Direct SoftAP access at `https://192.168.4.1/config` is also available. If the HTTPS port differs from 443, include it explicitly, for example `https://esp32-cistern-monitor.local:8443/config`; service advertisement does not change the port a browser uses for a typed URL.

mDNS can resolve the hostname on both the SoftAP and STA networks when their predefined interfaces are enabled under **Component config > mDNS > MDNS Predefined interfaces**. STA access requires the client to be on a network that can reach the device and supports mDNS multicast.

For verified device identity without bypassing certificate warnings, complete [HTTPS Server Identity](./docs/HTTPS_SERVER_IDENTITY.md), including the matching SAN and client-trust setup, before entering credentials.

These are the firmware's build-time defaults. They can be changed through `idf.py menuconfig` under **Application Configuration > Wifi Manager** and **Application Configuration > HTTPS Server**.

The configuration page is used for:

```text
Wi-Fi STA credentials
enabling or disabling individual sensors
BME280 address, sampling, and oversampling configuration
DS18B20 ROM address and sampling interval
TL136 converter address/channel, calibration, sampling interval, and full-scale range
SNTP configuration
MQTT broker URI and CA certificate
OTA URL and OTA server certificate
```

I2C GPIOs, the 1-Wire GPIO, and Modbus UART/RS-485 settings are build-time options under **Application Configuration** in `idf.py menuconfig`. The device also exposes current component status, active-device state, sensor readings, and firmware metadata.

With fresh NVS configuration and the default build settings, all sensors are disabled. Enable the connected sensors on the configuration page and, for the DS18B20, enter its 64-bit ROM address. Existing NVS settings are loaded on subsequent boots.

Save any pending configuration changes before clicking **Restart**. The device restarts using its saved configuration. If connected through the SoftAP, reconnect to the AP and reload the page once the device has restarted.

## 8. MQTT test setup

The MQTT test setup covers two brokers:

| Broker | Connection modes | Guide |
| :--- | :--- | :--- |
| Local Eclipse Mosquitto | TLS with broker verification, or mTLS with client-certificate authentication | [Local MQTT TLS Test Broker](./mqtt-broker/mosquitto/README.md) and [MQTT Mutual TLS](./mqtt-broker/MQTT_MUTUAL_TLS.md) |
| AWS IoT Core | mTLS with client-certificate authentication | [MQTT Mutual TLS](./mqtt-broker/MQTT_MUTUAL_TLS.md) |

### 8.1 Local Mosquitto with broker TLS

The [local Mosquitto guide](./mqtt-broker/mosquitto/README.md) covers broker certificates, the supplied `mosquitto.conf`, ESP32 runtime settings, and sensor payloads. Follow its opening build-setting note to use broker TLS without client-certificate authentication.

### 8.2 Mutual TLS with local Mosquitto and AWS IoT Core

The [MQTT Mutual TLS guide](./mqtt-broker/MQTT_MUTUAL_TLS.md) covers client identity generation, the supplied `mosquitto_mtls.conf`, AWS registration and policy setup, host-side tests, and [ESP32 build and runtime settings](./mqtt-broker/MQTT_MUTUAL_TLS.md#5-configure-and-test-the-esp32). Test results are recorded in [Current project status](#10-current-project-status).

## 9. OTA test setup

A local OpenSSL-based HTTPS OTA test server setup is provided in:

```text
ota-server/
```

See: [ota-server/README.md](./ota-server/README.md)


That README explains how to:

```text
create a local HTTPS server certificate
build a versioned OTA firmware binary
start openssl s_server
configure the ESP32 OTA URL and server certificate
trigger and verify an OTA update
```

## 10. Current project status

The current firmware includes optional Secure Boot v2, Release-mode Flash Encryption, and Flash Encryption-based NVS key protection. SDK configuration selects the unsecured or secured workflow described in [ESP32-S3 Hardware Security](./docs/ESP32-S3_HARDWARE_SECURITY.md).

v0.5 adds mDNS hostname resolution and HTTPS service advertisement, with a build-time hostname and listening port, a **Restart** button, and application logging controls separate from SDK logging. It also fixes Basic authentication denial handling: rejected requests stop before protected data is accessed or actions are performed. mDNS discovery, browser certificate validation, restart, and denied authentication have been tested on the target setup.

The HTTPS interface now provides a password-only login dialog backed by browser-managed Basic authentication. The authentication responses are described in [app_https_server](#app_https_server).

Verified so far:

```text
build and flash
SoftAP visibility
HTTPS configuration/status page
password-only HTTPS login (live device test confirmed by the maintainer)
mDNS hostname resolution and HTTPS service discovery
browser certificate validation for the configured .local hostname
Restart button with manual AP reconnection and page reload
rejection of requests with missing or invalid HTTPS credentials
NVS-backed configuration persistence
BME280 sampling
DS18B20 sampling over 1-Wire
TL136 water-level sampling through an R4CVA02 Modbus converter
runtime sensor enable/disable and device monitoring
SNTP with DHCP-provided NTP server
SNTP with static NTP server
MQTT TLS publishing of all supported sensor types to local Mosquitto
MQTT reconnect after broker restart
MQTT safe failure with invalid CA certificate
HTTPS OTA update using local OpenSSL server
firmware metadata display
versioned firmware binary generation
Secure Boot v2 and Release-mode Flash Encryption provisioning
encrypted NVS using a flash-protected key partition
signed OTA image and host-encrypted factory image generation
VS Code Full Clean -> Build Project -> Execute Custom Task -> Monitor Device
```

Confirmed successful sensor publishing from the ESP32 over mTLS to both brokers using the same locally issued client identity:

| Path | Observed result |
| :--- | :--- |
| ESP32 → local Mosquitto → `mosquitto_sub` | Repeated sensor payloads with `ESP_OK` and valid UTC sample timestamps |
| ESP32 → AWS IoT Core → AWS MQTT test client | Repeated sensor payloads with `ESP_OK` and valid UTC sample timestamps |

Earlier host-side publish/subscribe tests using `mosquitto_pub` and `mosquitto_sub` also succeeded against both brokers. Procedures are in [MQTT Mutual TLS](./mqtt-broker/MQTT_MUTUAL_TLS.md).

## 11. Known limitations

This is a capstone project and not a production-ready IoT product.

Known limitations:

```text
local test certificates are for development only
explicit build-time default credentials are provisional and require further security hardening
runtime changes of access credentials, including the SoftAP password, are not yet supported
no MQTT username/password support
OTA test setup uses a local development HTTPS server
no factory reset control
no automatic OTA rollback or startup confirmation
no migration between incompatible persisted configuration formats
```

Hardware security is opt-in; `sdkconfig.defaults` does not enable it. Once activated, security eFuses cannot be reset by changing SDK settings. JTAG debugging is disabled on the secured board, and later serial updates require the retained host key and a pre-encrypted image.

The custom serial task updates the factory application; it does not change an OTA-selected boot partition. Secure Download Mode does not authenticate the operator, so physical access can still permit destructive flash writes. Secure Boot does not by itself prevent rollback to older signed firmware, and neither Secure Boot nor Flash Encryption identifies a substituted board to the browser; see [HTTPS Server Identity](./docs/HTTPS_SERVER_IDENTITY.md).
