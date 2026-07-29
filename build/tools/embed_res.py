# -*- coding: utf-8 -*-
"""Generate a C++ header that embeds all matched files as base64 strings.

Usage (same as previous script):
  --src-dir   (directory to scan)
  --out-h     (output header path)
  --out-cc    (optional output source path; keeps large data out of headers)
  --depfile   (ninja depfile)
  --build-dir (build dir for depfile relative paths)
  --exts      (csv of extensions, default json,xml,js,ttf,html,png,ico)
  --gn-prefix (GN key prefix, default //resources)


  args = [
    "--src-dir",
    rebase_path("//chromium/cfgs", root_build_dir),
    "--out-h",
    rebase_path("$target_gen_dir/cfgs_embed_all.h", root_build_dir),
    "--depfile",
    rebase_path("$target_gen_dir/cfgs_embed_all.d", root_build_dir),
    "--build-dir",
    rebase_path(root_build_dir, root_build_dir),
    "--exts",
    "json,js,ttf,html,png,ico,Chromium,chromedriver",
  ]
"""
import os
import sys
import argparse
import base64


def chunk_text(s, size):
    return [s[i:i + size] for i in range(0, len(s), size)]


def list_files(root, exts, recursive=True):
    out = []
    walker = os.walk(root) if recursive else [(root, [], os.listdir(root))]
    for d, _, files in walker:
        for f in files:
            full = os.path.join(d, f)
            if not os.path.isfile(full):
                continue
            for ext in exts:
                if f.lower().endswith("." + ext):
                    rel = os.path.relpath(full, root).replace(os.sep, "/")
                    out.append((full, rel))
                    break
    out.sort()
    return out


def to_identifier(path):
    s = os.path.splitext(os.path.basename(path))[0]
    out = []
    for ch in s:
        out.append(ch if ch.isalnum() else "_")
    ident = "".join(out)
    if ident and ident[0].isdigit():
        ident = "_" + ident
    return ident or "res"


def norm_slash(p):
    return os.path.normpath(p).replace("\\", "/")


def compute_gn_key(src_dir, f_rel, gn_prefix):
    src_norm = norm_slash(src_dir).rstrip("/")
    f_norm = norm_slash(f_rel)
    rel = ""
    if f_norm == src_norm:
        rel = ""
    elif f_norm.startswith(src_norm + "/"):
        rel = f_norm[len(src_norm) + 1:]
    else:
        rel = os.path.basename(f_norm)
    rel = rel.lstrip("/")
    if rel:
        return gn_prefix.rstrip("/") + "/" + rel
    return gn_prefix.rstrip("/")


def parse_extra_files(items):
    out = []
    for item in items:
        if "=" not in item:
            raise ValueError("--extra-file must be in source=embedded/path form")
        source, rel = item.split("=", 1)
        out.append((source, norm_slash(rel).lstrip("/")))
    return out


def namespace_open(namespace):
    parts = [p for p in namespace.split("::") if p]
    return "".join(f"namespace {p} {{ " for p in parts)


def namespace_close(namespace):
    parts = [p for p in namespace.split("::") if p]
    return ("} " * len(parts)) + f"// namespace {namespace}\n"


def cpp_escape(s):
    return s.replace("\\", "\\\\").replace("\"", "\\\"")


def write_inline_header(out_h, entries, src_dir, gn_prefix, namespace, path_markers):
    os.makedirs(os.path.dirname(out_h), exist_ok=True)
    with open(out_h, "w", encoding="utf-8", newline="\n") as fp:
        w = fp.write
        w("// Generated. Do not edit.\n")
        w("#pragma once\n")
        w("#include <string>\n")
        w("#include <string_view>\n")
        w("#include <unordered_map>\n")
        w(namespace_open(namespace) + "\n\n")
        # Emit each resource as a lazily-built string assembled from short
        # literals. Adjacent C++ string literals are concatenated by the
        # compiler, which still triggers clang's overlength warning for large
        # embedded images, so keep every chunk in a separate append statement.
        for i, (f, _) in enumerate(entries):
            ident = to_identifier(f)
            var = f"k{ident}_{i}"
            with open(f, "rb") as rf:
                data = rf.read()
            b64 = base64.b64encode(data).decode("ascii")
            w(f"inline const std::string& {var}() {{\n")
            w("  static const std::string value = [] {\n")
            w("    std::string out;\n")
            w(f"    out.reserve({len(b64)});\n")
            for part in chunk_text(b64, 512):
                w(f"    out += \"{part}\";\n")
            w("    return out;\n")
            w("  }();\n")
            w("  return value;\n")
            w("}\n\n")
        # Map and accessor
        w("inline const std::unordered_map<std::string, std::string_view>& All() {\n")
        w("  static std::unordered_map<std::string, std::string_view> m({\n")
        for i, (f, rel) in enumerate(entries):
            ident = to_identifier(f)
            var = f"k{ident}_{i}"
            orig_key = norm_slash(f)
            gn_key = gn_prefix.rstrip("/") + "/" + norm_slash(rel).lstrip("/")
            w(f"    {{ std::string(\"{orig_key}\"), std::string_view({var}()) }},\n")
            w(f"    {{ std::string(\"{gn_key}\"), std::string_view({var}()) }},\n")
        w("  });\n")
        w("  return m;\n")
        w("}\n\n")
        w("inline std::string_view Get(std::string_view path) {\n")
        w("  std::string p(path);\n")
        w("  for (auto& ch : p) if (ch == '\\\\') ch = '/';\n")
        w("  auto& m = All();\n")
        w("  if (auto it = m.find(p); it != m.end()) return it->second;\n")
        w("  if (p.rfind(\"//\", 0) != 0) {\n")
        for marker_index, marker in enumerate(path_markers):
            marker = marker.replace("\\", "/")
            w(f"    size_t pos_{marker_index} = p.find(\"{marker}\");\n")
            w(f"    if (pos_{marker_index} != std::string::npos) {{\n")
            w(f"      std::string key = \"//\" + p.substr(pos_{marker_index});\n")
            w("      if (auto it2 = m.find(key); it2 != m.end()) return it2->second;\n")
            w("    }\n")
        w("  }\n")
        w("  return std::string_view();\n")
        w("}\n\n")
        w(namespace_close(namespace))


def write_split_header(out_h, namespace):
    os.makedirs(os.path.dirname(out_h), exist_ok=True)
    with open(out_h, "w", encoding="utf-8", newline="\n") as fp:
        w = fp.write
        w("// Generated. Do not edit.\n")
        w("#pragma once\n")
        w("#include <string>\n")
        w("#include <string_view>\n")
        w("#include <unordered_map>\n")
        w(namespace_open(namespace) + "\n\n")
        w("const std::unordered_map<std::string, std::string_view>& All();\n")
        w("std::string_view Get(std::string_view path);\n\n")
        w(namespace_close(namespace))


def write_split_source(out_cc, out_h, entries, src_dir, gn_prefix,
                       namespace, path_markers):
    os.makedirs(os.path.dirname(out_cc), exist_ok=True)
    header_name = os.path.basename(out_h)
    with open(out_cc, "w", encoding="utf-8", newline="\n") as fp:
        w = fp.write
        w("// Generated. Do not edit.\n")
        w(f"#include \"{cpp_escape(header_name)}\"\n\n")
        w("#include <string>\n\n")
        w("#if defined(__clang__)\n")
        w("#pragma clang diagnostic push\n")
        w("#pragma clang diagnostic ignored \"-Woverlength-strings\"\n")
        w("#elif defined(__GNUC__)\n")
        w("#pragma GCC diagnostic push\n")
        w("#pragma GCC diagnostic ignored \"-Woverlength-strings\"\n")
        w("#endif\n\n")
        w(namespace_open(namespace) + "\n\n")
        w("namespace {\n\n")
        for i, (f, _) in enumerate(entries):
            ident = to_identifier(f)
            var = f"k{ident}_{i}"
            data_var = f"{var}Data"
            with open(f, "rb") as rf:
                data = rf.read()
            b64 = base64.b64encode(data).decode("ascii")
            w(f"const char {data_var}[] =\n")
            for part in chunk_text(b64, 8192):
                w(f"    \"{part}\"\n")
            w("    ;\n\n")
            w(f"const std::string_view {var}({data_var}, "
              f"sizeof({data_var}) - 1);\n\n")
        w("} // namespace\n\n")
        w("const std::unordered_map<std::string, std::string_view>& All() {\n")
        w("  static const std::unordered_map<std::string, std::string_view> m({\n")
        for i, (f, rel) in enumerate(entries):
            ident = to_identifier(f)
            var = f"k{ident}_{i}"
            orig_key = norm_slash(f)
            gn_key = gn_prefix.rstrip("/") + "/" + norm_slash(rel).lstrip("/")
            w(f"    {{ std::string(\"{cpp_escape(orig_key)}\"), {var} }},\n")
            w(f"    {{ std::string(\"{cpp_escape(gn_key)}\"), {var} }},\n")
        w("  });\n")
        w("  return m;\n")
        w("}\n\n")
        w("std::string_view Get(std::string_view path) {\n")
        w("  std::string p(path);\n")
        w("  for (auto& ch : p) if (ch == '\\\\') ch = '/';\n")
        w("  const auto& m = All();\n")
        w("  if (auto it = m.find(p); it != m.end()) return it->second;\n")
        w("  if (p.rfind(\"//\", 0) != 0) {\n")
        for marker_index, marker in enumerate(path_markers):
            marker = marker.replace("\\", "/")
            w(f"    size_t pos_{marker_index} = p.find(\"{cpp_escape(marker)}\");\n")
            w(f"    if (pos_{marker_index} != std::string::npos) {{\n")
            w(f"      std::string key = \"//\" + p.substr(pos_{marker_index});\n")
            w("      if (auto it2 = m.find(key); it2 != m.end()) return it2->second;\n")
            w("    }\n")
        w("  }\n")
        w("  return std::string_view();\n")
        w("}\n\n")
        w(namespace_close(namespace))
        w("\n#if defined(__clang__)\n")
        w("#pragma clang diagnostic pop\n")
        w("#elif defined(__GNUC__)\n")
        w("#pragma GCC diagnostic pop\n")
        w("#endif\n")


def write_depfile(depfile, outputs, entries, build_dir):
    rels = [os.path.relpath(f, build_dir).replace("\\", "/") for f, _ in entries]
    os.makedirs(os.path.dirname(depfile), exist_ok=True)
    output_rels = [os.path.relpath(o, build_dir).replace("\\", "/")
                   for o in outputs]
    with open(depfile, "w", encoding="utf-8", newline="\n") as fp:
        fp.write(" ".join(output_rels) + ":")
        if rels:
            fp.write(" " + " ".join(rels))
        fp.write("\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src-dir", required=True,
                    help="source directory of cfgs (relative to build_dir)")
    ap.add_argument("--out-h", required=True)
    ap.add_argument("--out-cc")
    ap.add_argument("--depfile", required=True)
    ap.add_argument("--build-dir", required=True)
    ap.add_argument(
        "--exts", default="default json,xml,js,ttf,html,png,ico")
    ap.add_argument("--gn-prefix", default="//resources",
                    help="GN style key prefix")
    ap.add_argument("--namespace", default="chromium::cfgs",
                    help="C++ namespace for the generated accessor")
    ap.add_argument("--no-recursive", action="store_true",
                    help="scan only files directly under --src-dir")
    ap.add_argument("--path-marker", action="append",
                    default=["resources/"],
                    help="path segment that Get() can turn into a // key")
    ap.add_argument("--extra-file", action="append", default=[],
                    help="additional source=embedded/path file to include")
    args = ap.parse_args()

    exts = [e.strip().lower() for e in args.exts.split(",") if e.strip()]
    entries = list_files(args.src_dir, exts, recursive=not args.no_recursive)
    entries.extend(parse_extra_files(args.extra_file))
    entries.sort(key=lambda item: norm_slash(item[1]))
    outputs = [args.out_h]
    if args.out_cc:
        write_split_header(args.out_h, args.namespace)
        write_split_source(args.out_cc, args.out_h, entries, args.src_dir,
                           args.gn_prefix, args.namespace, args.path_marker)
        outputs.append(args.out_cc)
    else:
        write_inline_header(args.out_h, entries, args.src_dir, args.gn_prefix,
                            args.namespace, args.path_marker)
    write_depfile(args.depfile, outputs, entries, args.build_dir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
