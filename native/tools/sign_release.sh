#!/usr/bin/env sh
# Run on a trusted machine, not on the public CI runner.
set -eu
if [ "$#" -ne 2 ] || [ "$1" = "$2" ]; then
  echo "Usage: $0 aligned-unsigned.apk output.apk" >&2
  exit 2
fi
keydir=${LANTERNFEN_SIGNING_DIR:-$HOME/.config/lanternfen-signing}
key=$keydir/lanternfen-release.p12
password=$keydir/password
if [ ! -r "$key" ] || [ ! -r "$password" ]; then
  echo 'Missing persistent release credentials; restore them from your private backup.' >&2
  exit 2
fi
signer() {
  if [ -n "${APKSIGNER_JAR:-}" ]; then java -jar "$APKSIGNER_JAR" "$@"
  else "${APKSIGNER:-apksigner}" "$@"
  fi
}
digest() {
  signer verify --print-certs "$1" | awk '/^Signer #1 certificate SHA-256 digest:/ {print $NF}'
}
expected=890845c38694366e89549b9cdd0f82cabc471a445af3fda3d91cf7846112e19e
actual=$(keytool -exportcert -keystore "$key" -storepass:file "$password" -alias lanternfen-release | openssl dgst -sha256 | awk '{print $NF}')
if [ "$actual" != "$expected" ]; then
  echo 'Unexpected release certificate; refusing to sign with a different update key.' >&2
  exit 1
fi
tmp=$(mktemp "$(dirname "$2")/.lanternfen-signing.XXXXXX")
trap 'rm -f "$tmp" "$tmp.idsig"' EXIT
trap 'exit 1' HUP INT TERM
signer sign --ks "$key" --ks-type PKCS12 --ks-key-alias lanternfen-release \
  --ks-pass "file:$password" --v4-signing-enabled false \
  --out "$tmp" "$1"
if [ "$(digest "$tmp")" != "$expected" ]; then
  echo 'Signed APK did not verify with the pinned release certificate.' >&2
  exit 1
fi
chmod 644 "$tmp"
mv -f "$tmp" "$2"
printf 'Signed %s\nCertificate SHA-256: %s\n' "$2" "$expected"
