#!/usr/bin/env bash
# Download the TraqPoint ONNX model from the SpaceMIT model archive.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
MODEL=traqpoint_320x448.fp16.onnx
DST="$DIR/$MODEL"
URL="https://archive.spacemit.com/spacemit-ai/model_zoo/vision/traqpoint/$MODEL"
SOURCE="${1:-$URL}"

if [[ $# -gt 1 ]]; then
    printf 'Usage: %s [local-model-path-or-https-url]\n' "$0" >&2
    exit 2
fi
if [[ -s "$DST" ]]; then
    printf 'Already exists: %s\n' "$DST"
    exit 0
fi
TMP="$(mktemp "$DIR/$MODEL.XXXXXX")"
trap 'rm -f -- "$TMP"' EXIT
if [[ "$SOURCE" == https://* ]]; then
    curl --proto '=https' --proto-redir '=https' -fL --progress-bar -o "$TMP" -- "$SOURCE"
else
    if [[ ! -f "$SOURCE" ]]; then
        printf 'Model not found: %s\nUsage: %s [local-model-path-or-https-url]\n' "$SOURCE" "$0" >&2
        exit 1
    fi
    cp -- "$SOURCE" "$TMP"
fi
printf '%s  %s\n' 1de1a9ba8f35b6c348f1531ca4eb318fb511ff21635e4af73d9f8f68bdc86fdf "$TMP" | sha256sum --check --status || {
    printf 'Model checksum does not match the reference export.\n' >&2
    exit 1
}
mv -- "$TMP" "$DST"
printf 'Installed: %s\n' "$DST"
