#!/usr/bin/env python3
"""Validate the fixed study assets and produce a bounds-checked board bundle."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

MODEL_SHA = "cd590644d963867a2b6e5a1107f51fad663c41d79c149fbecbbb1f95fa81f49a"
TOKENIZER_SHA = "50a52ef822ee9e83de5ce9d0be0a025a773d019437f58b5ff9dcafb063ece361"
CONFIG = (288, 768, 6, 6, 6, 32000, 256)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--tokenizer", type=Path, required=True)
    parser.add_argument("--prepare", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--prompt", default="Once upon a time")
    parser.add_argument("--steps", type=int, default=32)
    args = parser.parse_args()
    if "\0" in args.prompt or len(args.prompt.encode()) > 512:
        parser.error("PROMPT must be NUL-free and at most 512 UTF-8 bytes")
    if not 1 <= args.steps <= 256:
        parser.error("STEPS must be in 1..256")
    model = args.model.read_bytes()
    tokenizer = args.tokenizer.read_bytes()
    for name, data, digest in (("model", model, MODEL_SHA), ("tokenizer", tokenizer, TOKENIZER_SHA)):
        if hashlib.sha256(data).hexdigest() != digest:
            parser.error(f"{name} SHA-256 does not match the pinned study asset")
    if len(model) != 60816028 or struct.unpack_from("<7i", model) != CONFIG:
        parser.error("unsupported model layout (requires the pinned stories15M)")
    args.out.mkdir(parents=True, exist_ok=True)
    prepared = args.out / "prepared.bin"
    subprocess.run([str(args.prepare.resolve()), str(args.tokenizer.resolve()),
                    args.prompt, str(prepared.resolve()), str(args.steps)], check=True)
    prep = prepared.read_bytes()
    count, = struct.unpack_from("<I", prep)
    prompt_tokens = struct.unpack_from(f"<{count}I", prep, 4)
    rope = prep[4 + 4 * count:]
    assert len(rope) == 256 * 48 * 4
    # Include BPE scores and a sorted vocabulary index for board-side encoding.
    max_token_length, = struct.unpack_from("<I", tokenizer)
    assert 1 <= max_token_length <= 128
    offset = 4
    strings = bytearray()
    string_offsets = []
    pieces = []
    scores = []
    for _ in range(32000):
        score, length = struct.unpack_from("<fi", tokenizer, offset)
        offset += 8
        piece = tokenizer[offset:offset + length]
        assert 0 <= length <= max_token_length and len(piece) == length and b"\0" not in piece
        pieces.append(piece)
        scores.append(score)
        string_offsets.append(len(strings))
        strings.extend(piece + b"\0")
        offset += length
    assert offset == len(tokenizer)
    blob = bytearray(80)

    def append(data):
        blob.extend(b"\0" * (-len(blob) % 16))
        start = len(blob)
        blob.extend(data)
        return start

    model_at = append(model)
    offsets_at = append(struct.pack("<32000I", *string_offsets))
    strings_at = append(strings)
    rope_at = append(rope)
    tokens_at = append(struct.pack(f"<{count}I", *prompt_tokens))
    prompt_at = append(args.prompt.encode() + b"\0")
    scores_at = append(struct.pack("<32000f", *scores))
    sorted_at = append(struct.pack("<32000I", *sorted(range(32000), key=pieces.__getitem__)))
    # Header fields shared with llama.h. All offsets are relative to the blob.
    fields = (0x32414D4C, 2, len(blob), model_at, len(model), offsets_at,
              strings_at, len(strings), rope_at, tokens_at, count, args.steps,
              prompt_at, len(args.prompt.encode()) + 1, scores_at, sorted_at,
              max_token_length, 0, 0, 0)
    struct.pack_into("<20I", blob, 0, *fields)
    (args.out / "assets.bin").write_bytes(blob)
    (args.out / "assets.S").write_text(
        '.section .llama_assets,"a",@progbits\n.balign 16\n'
        '.global llama_assets_start, llama_assets_end\nllama_assets_start:\n'
        '.incbin "assets.bin"\nllama_assets_end:\n')
    manifest = dict(model=str(args.model.resolve()), model_sha256=MODEL_SHA,
                    tokenizer_sha256=TOKENIZER_SHA, config=CONFIG,
                    prompt=args.prompt, prompt_tokens=prompt_tokens, steps=args.steps,
                    bundle_bytes=len(blob), bundle_sha256=hashlib.sha256(blob).hexdigest(),
                    sampling="greedy, temperature=0", precision="FP32, software arithmetic",
                    bundle_version=2, input="interactive UART, board-side BPE",
                    max_prompt_bytes=512)
    (args.out / "assets.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Packed {len(blob)} bytes; {count} prompt tokens; {args.steps} total steps")


if __name__ == "__main__":
    main()
