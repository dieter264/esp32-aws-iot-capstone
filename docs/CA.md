# Shared Local Certificate Authority

Use one private Certificate Authority (CA) to issue separate server certificates for the ESP32 HTTPS configuration server and the local Mosquitto test broker. Create the CA once, then reuse it when issuing or renewing those certificates.

If you already created `security/ca_secrets/ca.crt` and `ca.key` using the [HTTPS Server Identity guide](HTTPS_SERVER_IDENTITY.md), keep using them. No new CA is needed.

The minimal self-signed HTTPS server certificate from [project README, section 6.1](../README.md#https-certificate) is a server identity, not this shared CA.

## 1. Files and responsibilities

All paths below are relative to the project root:

| File | Purpose |
| :--- | :--- |
| `security/ca_secrets/ca.crt` | Public CA certificate; distribute to clients that must trust certificates issued by this CA |
| `security/ca_secrets/ca.key` | Encrypted CA private key; keep only in the trusted development environment for certificate signing |
| `security/ca_secrets/ca.srl` | Serial-number state created when the first server certificate is signed; reuse it for later issuance |

The `security/` directory is already ignored by Git. Keep a protected backup of the CA files and retain the key passphrase separately. Never commit the CA private key, embed it in firmware, or copy it to a broker or browser host. Services receive only their own server certificate and private key; clients receive the public CA certificate.

Use a separate server key for each device or service. Sharing the issuing CA does not mean sharing the ESP32's HTTPS server certificate or private key with Mosquitto. A client that trusts this CA relies on its issuance policy, so issue certificates only for identities you control.

## 2. Create the CA once

Install OpenSSL, then run these commands in a Linux shell **from the project root**. Run this block only if neither `ca.key` nor `ca.crt` exists; it replaces files at those paths. If a CA already exists, reuse it instead.

```bash
mkdir -p security/ca_secrets
chmod 700 security/ca_secrets

openssl genpkey -algorithm RSA -aes-256-cbc \
  -pkeyopt rsa_keygen_bits:3072 -out security/ca_secrets/ca.key
chmod 600 security/ca_secrets/ca.key

openssl req -x509 -new -sha256 -days 3650 \
  -key security/ca_secrets/ca.key -out security/ca_secrets/ca.crt \
  -subj "/CN=ESP32-S3 Private CA" \
  -addext "basicConstraints=critical,CA:TRUE" \
  -addext "keyUsage=critical,keyCertSign,cRLSign"
```

OpenSSL prompts for a passphrase when creating the encrypted key and again when using it to sign a certificate. Later certificate issuance also requires this passphrase.

Inspect the public CA certificate:

```bash
openssl x509 -in security/ca_secrets/ca.crt -noout \
  -subject -dates -ext basicConstraints,keyUsage
```

Check for `CA:TRUE` and certificate-signing key usage. Renew server certificates before they expire, and plan CA replacement before the CA expires. Replacing the CA requires updating trust on its clients.

## 3. Issue service certificates

Continue with the guide for the service being configured:

- [HTTPS Server Identity](HTTPS_SERVER_IDENTITY.md#example-device-certificate-signed-by-the-shared-ca): issue the ESP32's HTTPS server certificate, embed its certificate and key during the build, and configure browser trust.
- [Local MQTT TLS Test Broker](../mqtt-broker/mosquitto/README.md#4-create-certificates): issue the Mosquitto server certificate and configure the ESP32 MQTT client and local subscriber to trust the shared CA.

Both guides keep serial-number state at `security/ca_secrets/ca.srl`. Run their signing commands sequentially in the trusted development environment. If Mosquitto runs on another machine, transfer only its server certificate and server key there. Clients use the public CA certificate to verify the broker.

## 4. AWS IoT Core scope

This guide covers the local private CA. For AWS IoT Core, the device's trust in the AWS broker and AWS's authentication of the device are separate certificate roles: use the appropriate [AWS server-authentication CA](https://docs.aws.amazon.com/iot/latest/developerguide/server-authentication.html) to verify the endpoint, and a [registered device client certificate](https://docs.aws.amazon.com/iot/latest/developerguide/x509-client-certs.html) with its corresponding private key for client authentication. Creating this local CA does not configure either AWS role.

## 5. References

- [OpenSSL — req command](https://docs.openssl.org/3.0/man1/openssl-req/)
- [OpenSSL — x509 command](https://docs.openssl.org/3.0/man1/openssl-x509/)
