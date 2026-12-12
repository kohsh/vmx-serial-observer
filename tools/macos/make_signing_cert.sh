#!/usr/bin/env bash
# Creates a self-signed code-signing identity, "VSO Local Signing", in the
# login keychain, once. build_app.sh signs the app with it so the app keeps
# one designated requirement across rebuilds, and macOS's System Audio
# Recording permission (granted per signature) survives them.
#
# For local builds only: nothing outside this Mac trusts the certificate.
# Remove it with Keychain Access, or:
#   security delete-identity -c "VSO Local Signing"
set -euo pipefail

name="VSO Local Signing"
keychain="$HOME/Library/Keychains/login.keychain-db"

if security find-certificate -c "$name" "$keychain" >/dev/null 2>&1; then
  echo "\"$name\" is already in the login keychain."
  exit 0
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cat >"$work/cert.cnf" <<CNF
[req]
distinguished_name = dn
x509_extensions    = ext
prompt             = no
[dn]
CN = $name
[ext]
basicConstraints = critical, CA:false
keyUsage         = critical, digitalSignature
extendedKeyUsage = critical, codeSigning
CNF

# macOS's own LibreSSL writes a PKCS#12 the keychain can import.
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 3650 \
  -keyout "$work/key.pem" -out "$work/cert.pem" -config "$work/cert.cnf" 2>/dev/null
pass="vmxdeck-$RANDOM$RANDOM"
/usr/bin/openssl pkcs12 -export -inkey "$work/key.pem" -in "$work/cert.pem" \
  -name "$name" -out "$work/identity.p12" -passout "pass:$pass"

# -T lets codesign use the key without a keychain prompt.
security import "$work/identity.p12" -k "$keychain" -P "$pass" \
  -T /usr/bin/codesign >/dev/null
echo "Created \"$name\" in the login keychain."
