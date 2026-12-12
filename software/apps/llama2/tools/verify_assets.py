#!/usr/bin/env python3
"""Verify the bundled or explicitly selected pinned LLM assets."""
import argparse
import hashlib
import json
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def verify(path, asset):
    if not path.is_file():
        raise ValueError(f"{path}: file is missing")
    size = path.stat().st_size
    if size != asset["bytes"]:
        raise ValueError(f"{path}: expected {asset['bytes']} bytes, got {size}")
    actual = sha256(path)
    if actual != asset["sha256"]:
        raise ValueError(f"{path}: SHA-256 mismatch: {actual}")
    print(f"Verified {path} ({size} bytes, SHA-256 {actual})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", required=True, type=Path)
    parser.add_argument("--tokenizer", required=True, type=Path)
    args = parser.parse_args()
    if args.model.resolve() == args.tokenizer.resolve():
        parser.error("model and tokenizer paths must differ")
    manifest = json.loads((Path(__file__).resolve().parent.parent / "assets.lock.json").read_text())
    try:
        verify(args.model, manifest["model"])
        verify(args.tokenizer, manifest["tokenizer"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"verify-assets: {error}\n")


if __name__ == "__main__":
    main()
