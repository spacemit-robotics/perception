#!/bin/bash
# Download SuperPoint and its LightGlue matcher models from SpaceMIT model zoo.
# Run from anywhere; files are written next to this script.
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
BASE_SP="https://archive.spacemit.com/spacemit-ai/model_zoo/vision/superpoint"
BASE_LG="https://archive.spacemit.com/spacemit-ai/model_zoo/vision/lightglue"

download() {
    local url="$1" dst="$2"
    if [ -f "$dst" ]; then
        echo "already exists, skipping: $(basename "$dst")"
    else
        echo "downloading: $(basename "$dst")"
        curl -fL --progress-bar -o "$dst" "$url"
    fi
}

# SuperPoint extractor
# Note: upstream filename differs from local name (has _top512_batch1 suffix).
download \
    "$BASE_SP/superpoint_512x512_top512_batch1.q.onnx" \
    "$DIR/superpoint_512x512.q.onnx"

# LightGlue matcher weights for SuperPoint
download "$BASE_LG/lightglue_for_superpoint_512_depth1.fp16.onnx" \
         "$DIR/lightglue_for_superpoint_512_depth1.fp16.onnx"
download "$BASE_LG/lightglue_for_superpoint_512_depth9.fp16.onnx" \
         "$DIR/lightglue_for_superpoint_512_depth9.fp16.onnx"
download "$BASE_LG/gim_lightglue_for_superpoint_512_depth1.fp16.onnx" \
         "$DIR/gim_lightglue_for_superpoint_512_depth1.fp16.onnx"
download "$BASE_LG/gim_lightglue_for_superpoint_512_depth9.fp16.onnx" \
         "$DIR/gim_lightglue_for_superpoint_512_depth9.fp16.onnx"

echo "done."
