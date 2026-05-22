#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path


def normalize_key(name: str) -> str:
    value = name.lower().strip()
    value = re.sub(r"[^a-z0-9]+", "_", value)
    value = re.sub(r"_+", "_", value).strip("_")
    value = re.sub(r"_(png|jpg|jpeg)$", "", value)
    value = re.sub(r"_\d+$", "", value)
    return value


def build_pack(source_dir: Path, output_dir: Path) -> None:
    output_dir.mkdir(parents=True, exist_ok=True)
    pack_path = output_dir / "easy_modding_refs.pack"
    index_path = output_dir / "easy_modding_refs.index.json"

    png_files = sorted(source_dir.glob("*.png"), key=lambda path: path.name.lower())
    entries = []
    offset = 0

    with pack_path.open("wb") as pack_stream:
        for file_path in png_files:
            data = file_path.read_bytes()
            entries.append(
                {
                    "name": file_path.name,
                    "key": normalize_key(file_path.stem),
                    "offset": offset,
                    "size": len(data),
                }
            )
            pack_stream.write(data)
            offset += len(data)

    payload = {
        "entries": entries,
        "count": len(entries),
    }
    index_path.write_text(json.dumps(payload, indent=2), encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-dir", required=True)
    parser.add_argument("--output-dir", required=True)
    args = parser.parse_args()

    build_pack(Path(args.source_dir), Path(args.output_dir))


if __name__ == "__main__":
    main()
