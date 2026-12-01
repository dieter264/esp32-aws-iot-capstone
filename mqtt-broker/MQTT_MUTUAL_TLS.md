# MQTT Mutual TLS — Local Mosquitto and AWS IoT Core

## Goal

Use **one locally generated MQTT client identity** (X.509 certificate + private key) with either:

- a local Eclipse Mosquitto broker, or
- AWS IoT Core.

Both connections use standard MQTT over **mutual TLS (mTLS)** on TCP port **8883**.

For ESP32 build and runtime settings, see [Configure and test the ESP32](#5-configure-and-test-the-esp32). The host-side tests use `mosquitto_pub` and `mosquitto_sub` and do not require ESP-IDF or an AWS IoT SDK. For broker TLS without client-certificate authentication, follow the [local MQTT TLS guide](mosquitto/README.md).

Unless stated otherwise, run commands from `mqtt-broker/mosquitto/`, starting at the project root:

```bash
cd mqtt-broker/mosquitto
```

Server and client identity files are stored in the ignored `certs/` directory. Create or reuse the CA from [Shared Local Certificate Authority](../docs/CA.md) at `../../security/ca_secrets/`; no copy of the CA certificate is needed in `certs/`.

## Certificate and key layout

```text
Your existing local CA
├── ca.crt                    # Public CA certificate: safe to distribute
├── ca.key                    # CA private key: KEEP PRIVATE, never deploy
│
├── ESP32 / test MQTT client
│   ├── client.crt            # Signed by your local CA
│   └── client.key            # Private key, owned by client
│
└── Local Mosquitto server
    ├── server.crt            # Signed by your local CA; includes hostname/IP SAN
    └── server.key            # Private key, owned by Mosquitto

AWS IoT Core
└── AWS-managed MQTT broker
    ├── Server certificate    # Presented during TLS handshake
    └── Server private key    # Managed by AWS; never supplied to us

Client trust stores
├── Local Mosquitto: ca.crt
└── AWS IoT Core:  AmazonRootCA1.pem
```

## Certificate roles

mTLS checks both identities: the client verifies the broker's certificate and address, and the broker verifies the client's certificate and proof of private-key possession.

Paths in this table are relative to `mqtt-broker/mosquitto/`:

| Role | Local Mosquitto | AWS IoT Core |
|---|---|---|
| Broker identity | `certs/server.crt` and `certs/server.key`, issued by the local CA | AWS-managed certificate and private key |
| CA used by clients to verify the broker | `../../security/ca_secrets/ca.crt` | `certs/AmazonRootCA1.pem` |
| Client identity | `certs/client.crt` and `certs/client.key`, issued by the local CA | The same client certificate and key |
| Broker's client-authentication setup | Trust the local CA through Mosquitto's `cafile` | Register the client certificate, activate it, and attach an IoT policy |

The local CA signs separate server and client certificates. Its public `ca.crt` can be distributed; keep `ca.key` only in the trusted signing environment. Keep private keys and firmware containing them out of Git. AWS CA registration, described below, concerns the client's issuer; it does not replace Amazon Root CA 1 for broker verification.

## Obtain Amazon Root CA 1 for AWS broker verification

The AWS IoT Core `iot:Data-ATS` endpoint presents a server certificate chaining to Amazon Trust Services. Download the public **Amazon Root CA 1** certificate directly from the official Amazon Trust Services repository:

```bash
curl -fL -o certs/AmazonRootCA1.pem \
  https://www.amazontrust.com/repository/AmazonRootCA1.pem
```

Inspect the downloaded certificate:

```bash
openssl x509 -in certs/AmazonRootCA1.pem -noout -subject -issuer -dates
```

The subject and issuer should both identify **Amazon Root CA 1**. This is a public certificate shared across AWS accounts, Regions, and devices. Use it as the client-side broker CA, not as your own CA when registering client identities with AWS.

## Implementation sequence

### 1. Generate a client identity locally

Use your **existing** local CA; there is no need to create a second CA. Generate `client.key`, create a CSR, and sign a client certificate (`client.crt`) using the local CA. Include appropriate X.509 extensions, especially `CA:FALSE`, `digitalSignature`, and `extendedKeyUsage=clientAuth`.

Use the shared CA paths below, or your established CA signing process. OpenSSL prompts for the CA key's passphrase when signing:

```bash
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out certs/client.key
chmod 600 certs/client.key
openssl req -new -key certs/client.key -out certs/client.csr -subj '/CN=esp32-capstone'
cat > certs/client.ext <<'EXT'
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=clientAuth
subjectKeyIdentifier=hash
EXT
openssl x509 -req -in certs/client.csr \
  -CA ../../security/ca_secrets/ca.crt \
  -CAkey ../../security/ca_secrets/ca.key \
  -CAserial ../../security/ca_secrets/ca.srl -CAcreateserial \
  -out certs/client.crt -days 365 -sha256 -extfile certs/client.ext
openssl verify -CAfile ../../security/ca_secrets/ca.crt \
  -purpose sslclient certs/client.crt
```

### 2. Configure local Mosquitto for mTLS

The **server** needs its own `certs/server.crt` / `certs/server.key` signed by your CA. Create these using [the local broker certificate instructions](mosquitto/README.md#4-create-certificates). Its X.509 certificate should include `extendedKeyUsage=serverAuth` and a **Subject Alternative Name (SAN)** matching the hostname (or IP address) clients use.

The supplied [mosquitto_mtls.conf](mosquitto/mosquitto_mtls.conf) listens on port `8883`, requires client certificates, and uses the shared local CA to verify them. With `use_identity_as_username true`, the certificate's Common Name (CN) becomes the MQTT username. This small test setup has no topic restrictions: clients with valid certificates issued by the trusted CA may publish and subscribe to any topic.

Protect the server private key and grant the user running Mosquitto permission to read its certificate, key, and CA certificate.

Stop any broker already using port `8883`, then start the mTLS broker from `mqtt-broker/mosquitto/`:

```bash
mosquitto -c mosquitto_mtls.conf -v
```

The existing [mosquitto.conf](mosquitto/mosquitto.conf) uses the same port but does not require client certificates. Run only one configuration at a time. Use `mosquitto_mtls.conf` with firmware built with mTLS enabled and `mosquitto.conf` for the broker TLS setup described in the [local MQTT TLS guide](mosquitto/README.md).

### 3. Register the same client certificate with AWS IoT Core

In the AWS IoT console (correct account and Region):

1. **Optional:** Register the public `ca.crt` under **Security → Certificate authorities**. The recommended `SNI_ONLY` / multi-account mode does not require submitting the CA private key. Do not upload `ca.key`.
2. Under **Security → Certificates**, choose **Add certificate → Register certificates**. Select the registered CA if using that path, and upload **`client.crt` only**. Alternatively, register the client certificate without a registered CA.
3. Ensure the client certificate is **ACTIVE** and attach an AWS IoT **policy** to the client certificate that allows the required MQTT actions.
4. Use your account's **AWS IoT data endpoint**. TLS Server Name Indication (**SNI**) must carry the complete endpoint hostname, particularly for certificates registered in `SNI_ONLY` mode.

For the host-side tests below, AWS policy permissions are:

| MQTT operation | AWS IoT permission / resource type |
|---|---|
| Connect with client ID | `iot:Connect` on `client/<client-id>` |
| Publish to a topic | `iot:Publish` on `topic/<topic-name>` |
| Subscribe to a filter | `iot:Subscribe` on `topicfilter/<topic-filter>` |
| Receive a message | `iot:Receive` on `topic/<topic-name>` |

Registering the CA alone does not authorize its client certificates. Each client certificate must be registered, **ACTIVE**, and authorized by an IoT policy for this manual setup. A registered Thing is not required. For a single controlled device, manual registration avoids introducing fleet provisioning.

### 4. Test both brokers without ESP-IDF

From a Linux environment with Mosquitto clients installed, open two client terminals in `mqtt-broker/mosquitto/`. Set `BROKER_HOST` and `SERVER_CA` in **both** terminals, selecting the same destination:

```bash
# Select ONE destination at a time:
BROKER_HOST='mqtt.example.lan'  # Replace with broker hostname or IP matching server certificate SAN
SERVER_CA='../../security/ca_secrets/ca.crt'

# Or use AWS IoT Core instead:
# BROKER_HOST='<your-ats-iot-endpoint>'
# SERVER_CA='certs/AmazonRootCA1.pem'
```

For local tests, keep the broker from step 2 running. In terminal A:

```bash
mosquitto_sub \
  -h "$BROKER_HOST" -p 8883 \
  --cafile "$SERVER_CA" --cert certs/client.crt --key certs/client.key \
  -i 'capstone-sub' -t 'capstone/test' -q 1 -d
```

In terminal B:

```bash
mosquitto_pub \
  -h "$BROKER_HOST" -p 8883 \
  --cafile "$SERVER_CA" --cert certs/client.crt --key certs/client.key \
  -i 'capstone-pub' -t 'capstone/test' \
  -m '{"temperature":22.5,"humidity":48.2}' -q 1 -d
```

Expected indicators:

- `CONNACK (0)` — MQTT connection accepted after successful TLS handshake.
- `SUBACK` — topic subscription accepted.
- `PUBACK (RC:0)` — QoS 1 publication accepted by broker (not proof that every subscriber received it).
- Published payload appears in `mosquitto_sub` (and, for AWS, optionally in the AWS MQTT test client).
- `PINGREQ` / `PINGRESP` — connection keepalive works.

Use **different MQTT client IDs** for simultaneous publisher and subscriber connections. A subscription at QoS 1 can still receive messages at QoS 0 if the publisher used QoS 0. The AWS MQTT test client can also publish a message back to `mosquitto_sub` to check the reverse direction.

### 5. Configure and test the ESP32

After [generating the client identity](#1-generate-a-client-identity-locally), prepare the firmware files **from the project root**:

```bash
mkdir -p components/app_mqtt_client/certs
cp mqtt-broker/mosquitto/certs/client.crt components/app_mqtt_client/certs/client.crt
cp mqtt-broker/mosquitto/certs/client.key components/app_mqtt_client/certs/client.key
chmod 600 components/app_mqtt_client/certs/client.key
idf.py menuconfig
```

Under **Application Configuration → MQTT Client**:

- Check **Enable MQTT mutual TLS** (`CONFIG_APP_MC_USE_MTLS`). The build embeds `client.crt` and `client.key` into the firmware.
- Use **MQTT QoS level** `0` or `1` for AWS IoT Core.
- Check **MQTT Client ID** and the sensor topic settings. Their default values are used in the AWS permissions below; the configuration page displays the values from the running build.

Build with `idf.py build` and install using the [project build and flash instructions](../README.md#6-build-and-flash). For an already secured board, retain its security settings and keys and use the [hardware-security update workflow](../docs/ESP32-S3_HARDWARE_SECURITY.md#5-routine-builds-and-updates).

On the ESP32 HTTPS configuration page, fill in the MQTT fields according to the destination. **Certificate paths in this table are relative to the project root**; paste the complete PEM contents into **Broker CA Certificate PEM**:

| Field | Local Mosquitto | AWS IoT Core |
|---|---|---|
| Broker URI | `mqtts://<BROKER_IP>:8883`, matching the broker certificate SAN | `mqtts://<your-ats-iot-endpoint>:8883` |
| Broker CA Certificate PEM | Contents of `security/ca_secrets/ca.crt` | Contents of `mqtt-broker/mosquitto/certs/AmazonRootCA1.pem` |

For AWS, copy the account-specific data endpoint from the IoT Core console's **Settings**, such as `<prefix>-ats.iot.eu-central-1.amazonaws.com`, into the URI above without `/mqtt` or another path. The client identity stays embedded in the firmware; the runtime PEM field is for verifying the **broker**, not for the client certificate.

The IoT policy attached to the client certificate must also authorize the **firmware's** client ID and sensor topics. With default menuconfig values, allow these resources, prefixed with `arn:aws:iot:<region>:<account-id>:`:

| Action | Resource suffix |
|---|---|
| `iot:Connect` | `client/001-esp32s3` |
| `iot:Publish` | `topic/devices/001-esp32s3/*` |

The `*` above is an AWS policy wildcard covering the sensor topics under this device prefix. Adapt the resources if you change the build's client ID or topic settings. Host-test permissions for `capstone-sub`, `capstone-pub`, and `capstone/test` alone do not authorize the ESP32. See the [AWS publish/subscribe policy examples](https://docs.aws.amazon.com/iot/latest/developerguide/pub-sub-policy.html).

Keep `mosquitto_mtls.conf` running for the local test, or ensure the AWS client certificate is active with the policy attached. Enable at least one connected sensor and click **Save Configuration**. Confirm that MQTT connects, then observe the firmware's publications:

- **Local Mosquitto:** use the subscriber from [the host-side test](#4-test-both-brokers-without-esp-idf), changing its topic filter to `devices/001-esp32s3/#`.
- **AWS IoT Core:** open the console's **MQTT test client** and subscribe to `devices/001-esp32s3/#`.

Substitute the device prefix shown by the running firmware if different. The firmware publishes sensor messages using the [documented topics and payload format](mosquitto/README.md#topics-and-payload-units); verify `error_status` and `sample_time_valid` as described there.

## References

- [AWS IoT — X.509 client certificates](https://docs.aws.amazon.com/iot/latest/developerguide/x509-client-certs.html)
- [AWS IoT — Manage your CA certificates](https://docs.aws.amazon.com/iot/latest/developerguide/manage-your-CA-certs.html)
- [AWS IoT — Register a client certificate manually](https://docs.aws.amazon.com/iot/latest/developerguide/manual-cert-registration.html)
- [AWS IoT — Device communication protocols and ports](https://docs.aws.amazon.com/iot/latest/developerguide/protocols.html)
- [AWS IoT — Publish/subscribe policy examples](https://docs.aws.amazon.com/iot/latest/developerguide/pub-sub-policy.html)
- [Eclipse Mosquitto — `mosquitto.conf` reference](https://mosquitto.org/man/mosquitto-conf-5.html)
