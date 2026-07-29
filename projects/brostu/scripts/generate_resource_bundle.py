#!/usr/bin/env python3
import argparse
import os
import zipfile


def iter_files(root):
    for dirpath, _, filenames in os.walk(root):
        for filename in filenames:
            full = os.path.join(dirpath, filename)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            yield full, rel


def bytes_to_cpp(data, symbol):
    items = [f"0x{b:02x}" for b in data]
    lines = []
    for i in range(0, len(items), 12):
        lines.append("    " + ", ".join(items[i : i + 12]))
    body = ",\n".join(lines)
    return (
        f"inline constexpr unsigned char {symbol}[] = {{\n"
        f"{body}\n"
        f"}};\n"
        f"inline constexpr std::size_t {symbol}Size = sizeof({symbol});\n"
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--res-dir", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--zip-output", required=True)
    parser.add_argument("--font", action="append", default=[])
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.output), exist_ok=True)
    os.makedirs(os.path.dirname(args.zip_output), exist_ok=True)

    with zipfile.ZipFile(args.zip_output, "w", zipfile.ZIP_DEFLATED) as zf:
        for full, rel in iter_files(args.res_dir):
            zf.write(full, rel)
        for item in args.font:
            source, arcname = item.split("=", 1)
            zf.write(source, arcname.replace("\\", "/"))

    with open(args.zip_output, "rb") as fp:
        data = fp.read()

    header = (
        "#pragma once\n\n"
        "#include <cstddef>\n\n"
        "namespace brostu::embedded_resources {\n\n"
        + bytes_to_cpp(data, "kBrostuResourcesZip")
        + "\n} // namespace brostu::embedded_resources\n"
    )
    with open(args.output, "w", encoding="utf-8", newline="\n") as fp:
        fp.write(header)


if __name__ == "__main__":
    main()
