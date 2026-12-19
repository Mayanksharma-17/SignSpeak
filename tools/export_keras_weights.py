#!/usr/bin/env python3
"""Export trained Keras v3 GRU model weights from best_isl_gru.keras to a compact
zero-dependency binary format (SSW1) for pure C++20 inference.
"""
import json
import os
import struct
import subprocess
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODELS_DIR = os.path.join(ROOT, "models")
KERAS_PATH = os.path.join(MODELS_DIR, "best_isl_gru.keras")
SPEC_PATH = os.path.join(MODELS_DIR, "feature_spec.json")
OUT_BIN = os.path.join(MODELS_DIR, "isl_gru_weights.bin")

TENSOR_SPECS = [
    ("/layers/gru/cell/vars/0", 147 * 192),
    ("/layers/gru/cell/vars/1", 64 * 192),
    ("/layers/gru/cell/vars/2", 2 * 192),
    ("/layers/gru_1/cell/vars/0", 64 * 192),
    ("/layers/gru_1/cell/vars/1", 64 * 192),
    ("/layers/gru_1/cell/vars/2", 2 * 192),
    ("/layers/dense/vars/0", 64 * 128),
    ("/layers/dense/vars/1", 128),
    ("/layers/dense_1/vars/0", 128 * 260),
    ("/layers/dense_1/vars/1", 260),
]


def main():
    with open(SPEC_PATH, "r", encoding="utf-8") as f:
        spec = json.load(f)

    T = int(spec["T"])
    F = int(spec["F"])
    C = int(spec["num_classes"])
    assert (T, F, C) == (30, 147, 260), f"Unexpected spec: {spec}"

    with tempfile.TemporaryDirectory() as tmp:
        with zipfile.ZipFile(KERAS_PATH, "r") as z:
            h5_path = z.extract("model.weights.h5", tmp)

        chunks = []
        # Header: magic(4s) + version(u32) + T, F, H1, H2, D1, C (6 x u32)
        chunks.append(struct.pack("<4s7I", b"SSW1", 1, T, F, 64, 64, 128, C))

        total_floats = 0
        for idx, (ds_path, expected_count) in enumerate(TENSOR_SPECS):
            raw_bin = os.path.join(tmp, f"t{idx}.bin")
            subprocess.run(
                ["h5dump", "-d", ds_path, "-b", "LE", "-o", raw_bin, h5_path],
                check=True,
                stdout=subprocess.DEVNULL,
            )
            data = open(raw_bin, "rb").read()
            actual_count = len(data) // 4
            assert actual_count == expected_count, (
                f"Tensor {ds_path}: expected {expected_count} floats, got {actual_count}"
            )
            chunks.append(data)
            total_floats += actual_count

    with open(OUT_BIN, "wb") as f:
        for ch in chunks:
            f.write(ch)

    print(f"Exported {OUT_BIN}: {os.path.getsize(OUT_BIN)} bytes ({total_floats} float32 params)")


if __name__ == "__main__":
    main()
