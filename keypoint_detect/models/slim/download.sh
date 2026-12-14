#!/usr/bin/env bash
# Download the SLiM ONNX models from the SpaceMIT model archive, or install a local export.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
BASE_URL="https://archive.spacemit.com/spacemit-ai/model_zoo/vision/slim"
SOURCE="${1:-}"
if [[ $# -gt 1 ]]; then
    printf 'Usage: %s [local-slim-model-directory]\n' "$0" >&2
    exit 2
fi

models=(
    slim_frame_encoder_640x640.fp16.onnx
    slim_pair_backbone_640x640.fp16.onnx
    slim_coarse_640x640_k512.fp16.onnx
    slim_refine_640x640.fp16.onnx
)
if [[ -n "$SOURCE" ]]; then
    for model in "${models[@]}"; do
        if [[ ! -s "$DIR/$model" && ! -s "$SOURCE/$model" ]]; then
            printf 'Missing model: %s\n' "$SOURCE/$model" >&2
            exit 1
        fi
    done
fi
for model in "${models[@]}"; do
    dst="$DIR/$model"
    if [[ -s "$dst" ]]; then
        printf 'Already exists: %s\n' "$dst"
        continue
    fi
    tmp="$(mktemp "$dst.XXXXXX")"
    trap 'rm -f -- "$tmp"' EXIT
    if [[ -n "$SOURCE" ]]; then
        cp -- "$SOURCE/$model" "$tmp"
    else
        curl --proto '=https' --proto-redir '=https' -fL --progress-bar -o "$tmp" -- "$BASE_URL/$model"
    fi
    if [[ ! -s "$tmp" ]]; then
        printf 'Empty model: %s\n' "$model" >&2
        exit 1
    fi
    mv -- "$tmp" "$dst"
    trap - EXIT
    printf 'Installed: %s\n' "$dst"
done
