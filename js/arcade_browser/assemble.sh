#!/bin/bash
# Usage: assemble.sh <directory containing Play.js and Play.wasm> <output directory>
set -euo pipefail

ZXING_VERSION=3.1.9
ZXING_SHA512="JcAPYEebzxAg739eg3d3x9CQEFFDL/kjeFExjAT976w2ULqdOz5spxSZhi+QC/Ge8vF6Q8jGHhNsjGtoNSeu/Q=="

SOURCE_DIR="$(cd "$(dirname "$0")" && pwd)"
PLAY_DIR="$1"
OUTPUT_DIR="$2"

mkdir -p "$OUTPUT_DIR/zxing"
cp -R "$SOURCE_DIR/public/." "$OUTPUT_DIR/"
cp "$PLAY_DIR/Play.js" "$PLAY_DIR/Play.wasm" "$SOURCE_DIR/../../License.txt" "$OUTPUT_DIR/"

# Barcode reading library, served from the same origin since the page is cross-origin isolated.
TEMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TEMP_DIR"' EXIT
curl -sSfL -o "$TEMP_DIR/zxing.tgz" "https://registry.npmjs.org/zxing-wasm/-/zxing-wasm-$ZXING_VERSION.tgz"
ACTUAL_SHA512="$(openssl dgst -sha512 -binary "$TEMP_DIR/zxing.tgz" | base64 | tr -d '\n')"
if [ "$ACTUAL_SHA512" != "$ZXING_SHA512" ]; then
	echo "zxing-wasm package doesn't match its expected hash." >&2
	exit 1
fi
tar xzf "$TEMP_DIR/zxing.tgz" -C "$TEMP_DIR"
cp "$TEMP_DIR/package/dist/iife/reader/index.js" "$OUTPUT_DIR/zxing/zxing_reader.js"
cp "$TEMP_DIR/package/dist/reader/zxing_reader.wasm" "$TEMP_DIR/package/LICENSE" "$OUTPUT_DIR/zxing/"
