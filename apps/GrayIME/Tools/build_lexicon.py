"""Compile weighted phrases from the pinned Rime Ice dictionary into a T9 index."""
import argparse
from collections import defaultdict
import hashlib
from pathlib import Path
import re
import struct

DIGITS = str.maketrans("abcdefghijklmnopqrstuvwxyz", "22233344455566677778889999")
MAX_KEYS = 18


def load_entries(source):
    unique = set()
    for name in ("8105", "base"):
        path = source / "cn_dicts" / (name + ".dict.yaml")
        for line in path.read_text(encoding="utf-8").split("\n...\n", 1)[1].splitlines():
            if not line or line.startswith("#"):
                continue
            columns = line.split("\t")
            if len(columns) != 3:
                continue
            word, reading, weight = columns
            if not word or not re.fullmatch(r"[a-z]+(?: [a-z]+)*", reading):
                continue
            try:
                weight = min(int(weight), 2**32 - 1)
            except ValueError:
                continue
            if weight < 0 or (len(word) > 1 and weight < 30):
                continue
            if (word, reading) not in unique:
                unique.add((word, reading))
                yield word, reading, weight


def make_index(source, output):
    exact, partial = defaultdict(list), defaultdict(list)
    for word, reading, weight in load_entries(source):
        key = reading.replace(" ", "").translate(DIGITS)
        if len(key) > MAX_KEYS:
            continue
        entry = (word, reading, weight)
        exact[int(key)].append(entry)
        # A completion can fill the last syllable of a word, never an untyped syllable.
        final = reading.split()[-1]
        for missing in range(1, len(final)):
            partial[int(key[:-missing])].append(entry)

    index = bytearray()
    payload = bytearray()
    counts = {"exact": 0, "partial": 0}
    for key in sorted(set(exact) | set(partial)):
        seen = set()
        start = len(payload)
        for entries, limit, group in ((exact[key], 140, "exact"), (partial[key], 36, "partial")):
            count = 0
            for word, reading, weight in sorted(entries, key=lambda item: (-item[2], item[0], item[1])):
                if (word, reading) in seen:
                    continue
                seen.add((word, reading))
                payload.extend(f"{word}\t{reading}\t{weight}\t{int(group == 'exact')}\n".encode("utf-8"))
                count += 1
                if count == limit:
                    break
            counts[group] += count
        index.extend(struct.pack("<QII", key, start, len(payload) - start))
    content = b"GRAYT9\x01\x00" + struct.pack("<I", len(index) // 16) + index + payload
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(content)
    print(f"{len(index) // 16:,} buckets, {counts}, {len(content):,} bytes")
    print(hashlib.sha256(content).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("rime_ice_dir", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    make_index(options.rime_ice_dir, options.output)
