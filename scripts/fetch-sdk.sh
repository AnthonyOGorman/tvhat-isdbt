#!/bin/sh
# Download Sony's CXD2880 SDK files into sdk/ from a public repository, and check that they are the tested ones.
set -eu
cd "$(dirname "$0")/.."
commit=879c7bad71739e81630e14db7fff627817919d19
url=https://raw.githubusercontent.com/kansonkong/libatsc3/$commit/android/atsc3_phy_sony/src/jni/sony/demod/api/CXD2880
mkdir -p sdk
while read -r sum file; do
	[ -s "sdk/$file" ] || curl -fsS --retry 3 -o "sdk/$file" "$url/$file"
done < scripts/sdk.sha256
cd sdk
sha256sum --quiet -c ../scripts/sdk.sha256
echo "SDK ready"
