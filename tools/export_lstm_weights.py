#!/usr/bin/env python3
"""Exports Keras 3 isl_lstm_best.keras weights to compact IEEE-754 float32 binary (SSL1).

Architecture verified from config.json:
  Bidirectional(LSTM(128, return_sequences=True), merge_mode='concat')  [42, 3] -> [42, 256]
  LSTM(64, return_sequences=False)                                        [42, 256] -> [64]
  Dense(128, activation='relu')                                           [64] -> [128]
  Dense(35, activation='softmax')                                         [128] -> [35]
"""
import os
import re
import struct
import subprocess
import sys
import zipfile


def parse_h5_floats(h5_path: str, dataset_path: str) -> list[float]:
    raw = subprocess.check_output(["h5dump", "-d", dataset_path, "-y", h5_path], text=True)
    idx = raw.find("DATA {")
    if idx < 0:
        raise RuntimeError(f"DATA block missing in {dataset_path}")
    body = raw[idx:]
    nums = [float(x) for x in re.findall(r"[-+]?(?:\d*\.\d+|\d+)(?:[eE][-+]?\d+)?", body)]
    return nums


def mean(vals: list[float]) -> float:
    return sum(vals) / max(1, len(vals))


def main() -> int:
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    keras_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "models", "new_lstm", "isl_lstm_best.keras")
    out_path = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "models", "isl_lstm_weights.bin")

    tmp_h5 = "/tmp/signspeak_lstm_weights.h5"
    with zipfile.ZipFile(keras_path, "r") as zf:
        with open(tmp_h5, "wb") as f:
            f.write(zf.read("model.weights.h5"))

    datasets = [
        ("fwd_kernel", "/layers/bidirectional/forward_layer/cell/vars/0", 3 * 512),
        ("fwd_recurrent_kernel", "/layers/bidirectional/forward_layer/cell/vars/1", 128 * 512),
        ("fwd_bias", "/layers/bidirectional/forward_layer/cell/vars/2", 512),
        ("bwd_kernel", "/layers/bidirectional/backward_layer/cell/vars/0", 3 * 512),
        ("bwd_recurrent_kernel", "/layers/bidirectional/backward_layer/cell/vars/1", 128 * 512),
        ("bwd_bias", "/layers/bidirectional/backward_layer/cell/vars/2", 512),
        ("lstm2_kernel", "/layers/lstm/cell/vars/0", 256 * 256),
        ("lstm2_recurrent_kernel", "/layers/lstm/cell/vars/1", 64 * 256),
        ("lstm2_bias", "/layers/lstm/cell/vars/2", 256),
        ("dense1_kernel", "/layers/dense/vars/0", 64 * 128),
        ("dense1_bias", "/layers/dense/vars/1", 128),
        ("dense2_kernel", "/layers/dense_1/vars/0", 128 * 35),
        ("dense2_bias", "/layers/dense_1/vars/1", 35),
    ]

    try:
        tensors: dict[str, list[float]] = {}
        for name, dpath, expected_len in datasets:
            vals = parse_h5_floats(tmp_h5, dpath)
            if len(vals) != expected_len:
                raise RuntimeError(f"{name}: expected {expected_len}, got {len(vals)}")
            tensors[name] = vals
    finally:
        if os.path.exists(tmp_h5):
            os.remove(tmp_h5)

    # Sanity-check Keras LSTM forget-gate bias (~1.0 due to unit_forget_bias=True -> slice [u:2u]).
    fb = tensors["fwd_bias"]
    print(f"fwd_bias slice means [i,f,c,o]: {mean(fb[0:128]):.3f}, {mean(fb[128:256]):.3f}, {mean(fb[256:384]):.3f}, {mean(fb[384:512]):.3f}")

    with open(out_path, "wb") as out:
        # Magic SSL1 + [seq_len=42, feat_dim=3, bi_units=128, lstm2_units=64, dense1_units=128, num_classes=35]
        out.write(b"SSL1")
        out.write(struct.pack("<6I", 42, 3, 128, 64, 128, 35))
        total = 0
        for name, _, _ in datasets:
            vals = tensors[name]
            out.write(struct.pack(f"<{len(vals)}f", *vals))
            total += len(vals)

    print(f"Exported {out_path}: {os.path.getsize(out_path)} bytes ({total} float32 params)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
