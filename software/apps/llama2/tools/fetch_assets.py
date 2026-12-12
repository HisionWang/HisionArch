#!/usr/bin/env python3
"""Download the pinned model and tokenizer, validating before atomic install."""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile
import urllib.request


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def fetch(destination, asset):
    if destination.exists():
        if sha256(destination) != asset["sha256"]:
            raise ValueError(f"{destination}: SHA-256 mismatch; move or remove this file before retrying")
        print(f"Verified existing {destination}", flush=True)
        return
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        print(f"Downloading {asset['url']}", flush=True)
        request = urllib.request.Request(asset["url"], headers={"User-Agent": "HisionArch-llama2/1"})
        with urllib.request.urlopen(request, timeout=60) as response:
            with tempfile.NamedTemporaryFile(dir=destination.parent, prefix=destination.name + ".", delete=False) as output:
                temporary = Path(output.name)
                total = 0
                while chunk := response.read(1024 * 1024):
                    total += len(chunk)
                    if total > asset["bytes"]:
                        raise ValueError(f"{destination}: download exceeds pinned size")
                    output.write(chunk)
        if temporary.stat().st_size != asset["bytes"] or sha256(temporary) != asset["sha256"]:
            raise ValueError(f"{destination}: downloaded size or SHA-256 mismatch")
        temporary.replace(destination)
        print(f"Verified and installed {destination}", flush=True)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", required=True, type=Path)
    parser.add_argument("--tokenizer", required=True, type=Path)
    args = parser.parse_args()
    if args.model.resolve() == args.tokenizer.resolve():
        parser.error("model and tokenizer paths must differ")
    manifest = json.loads((Path(__file__).resolve().parent.parent / "assets.lock.json").read_text())
    try:
        fetch(args.model, manifest["model"])
        fetch(args.tokenizer, manifest["tokenizer"])
    except (OSError, ValueError) as error:
        parser.exit(1, f"fetch-assets: {error}\n")


if __name__ == "__main__":
    main()
