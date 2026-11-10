"""CLI orchestrator for ngspice model migration.

Usage::

    python -m ngspice_migrate DESCRIPTOR NGSPICE_DIR OUTPUT_DIR [--dry-run]

Reads a YAML descriptor, translates the C source files through the 8-pass
pipeline, generates supporting headers/shims/adapters, and writes everything
to the output directory.
"""

from __future__ import annotations

import argparse
import glob
import sys
from pathlib import Path

from .descriptor import load_descriptor
from .transformer import Transformer
from .gen_def import generate_def_hpp
from .gen_shim import generate_shim_hpp, generate_shim_cpp
from .gen_adapter import generate_adapter_hpp, generate_adapter_cpp
from .gen_model_card import generate_model_card_hpp, generate_model_card_cpp
from .gen_parser import generate_parser_hpp
from .gen_cmake import generate_cmake
from .gen_test import generate_test_cmake, generate_test_compare, generate_circuits
from .validation import validate_migration


def _write_file(path: Path, content: str, *, dry_run: bool) -> None:
    """Write *content* to *path*, or print what would be written in dry-run mode."""
    if dry_run:
        print(f"  [dry-run] would write {path}  ({len(content)} bytes)")
    else:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        print(f"  wrote {path}  ({len(content)} bytes)")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="ngspice_migrate",
        description="Migrate an ngspice device model to neospice C++.",
    )
    parser.add_argument("descriptor", type=Path, help="Path to the YAML descriptor file")
    parser.add_argument("ngspice_dir", type=Path, help="Path to the ngspice device source directory")
    parser.add_argument("output_dir", type=Path, help="Path to the output directory")
    parser.add_argument("--dry-run", action="store_true", help="Print what would be generated without writing files")
    parser.add_argument("--gen-tests", action="store_true", help="Also generate test scaffolding")
    parser.add_argument("--test-dir", type=Path, default=None, help="Override test output directory (default: inferred from output_dir)")
    parser.add_argument(
        "--only", action="append", default=None, metavar="ROLE",
        help="Translate only the source_files entry with this role (repeatable), "
             "writing <ns>_<role>.cpp and nothing else. Use it to add or refresh "
             "one translated routine of a device whose adapter is maintained by hand.")
    args = parser.parse_args(argv)

    descriptor_path: Path = args.descriptor
    ngspice_dir: Path = args.ngspice_dir
    output_dir: Path = args.output_dir
    dry_run: bool = args.dry_run

    # ------------------------------------------------------------------
    # 1. Load descriptor
    # ------------------------------------------------------------------
    print(f"Loading descriptor: {descriptor_path}")
    desc = load_descriptor(descriptor_path)
    ns = desc.namespace

    # ------------------------------------------------------------------
    # 2. Create transformer
    # ------------------------------------------------------------------
    cfg = desc.to_transformer_config()
    transformer = Transformer(cfg)

    # ------------------------------------------------------------------
    # 3. Translate source files
    # ------------------------------------------------------------------
    generated_sources: list[str] = []
    setup_content: str = ""
    load_content: str = ""
    devsup_content: str = ""
    acld_content: str = ""
    noi_content: str = ""
    trunc_content: str = ""

    print(f"\nTranslating source files (namespace={ns}):")
    if args.only:
        unknown = [r for r in args.only if r not in desc.source_files]
        if unknown:
            print(f"ERROR: no source_files role {unknown} in {descriptor_path}", file=sys.stderr)
            return 2
    for role, filename in desc.source_files.items():
        if args.only and role not in args.only:
            continue
        src_path = ngspice_dir / filename
        if not src_path.exists():
            print(f"  WARNING: {src_path} not found, skipping", file=sys.stderr)
            continue

        raw = src_path.read_text(encoding="utf-8", errors="replace")
        translated = transformer.translate(raw)

        out_name = f"{ns}_{role}.cpp"
        out_path = output_dir / out_name
        _write_file(out_path, translated, dry_run=dry_run)
        generated_sources.append(out_name)

        # Keep setup/load/devsup content for generation & validation
        if role == "setup":
            setup_content = translated
        elif role == "load":
            load_content = translated
        elif role == "devsup":
            devsup_content = translated

    if args.only:
        return 0

    # Read optional AC load file (raw ngspice source for extraction)
    if desc.ac_load_file:
        acld_path = ngspice_dir / desc.ac_load_file
        if acld_path.exists():
            acld_content = acld_path.read_text(encoding="utf-8", errors="replace")
            print(f"  read AC load file: {acld_path}")
        else:
            print(f"  WARNING: AC load file {acld_path} not found", file=sys.stderr)

    # Read optional noise file (raw ngspice source for extraction)
    if desc.noise_file:
        noi_path = ngspice_dir / desc.noise_file
        if noi_path.exists():
            noi_content = noi_path.read_text(encoding="utf-8", errors="replace")
            print(f"  read noise file: {noi_path}")
        else:
            print(f"  WARNING: noise file {noi_path} not found", file=sys.stderr)

    # Read optional truncation file (raw ngspice source for extraction)
    if desc.trunc_file:
        trunc_path = ngspice_dir / desc.trunc_file
        if trunc_path.exists():
            trunc_content = trunc_path.read_text(encoding="utf-8", errors="replace")
            print(f"  read truncation file: {trunc_path}")
        else:
            print(f"  WARNING: truncation file {trunc_path} not found", file=sys.stderr)

    # ------------------------------------------------------------------
    # 4. Generate _def.hpp from *def*.h
    # ------------------------------------------------------------------
    print("\nGenerating def header:")
    def_content: str = ""
    def_headers = sorted(glob.glob(str(ngspice_dir / "*def*.h")))
    if def_headers:
        def_src_path = Path(def_headers[0])
        def_raw = def_src_path.read_text(encoding="utf-8", errors="replace")
        def_content = generate_def_hpp(def_raw, desc)
        def_out = output_dir / f"{ns}_def.hpp"
        _write_file(def_out, def_content, dry_run=dry_run)
    else:
        print("  WARNING: no *def*.h found in ngspice_dir", file=sys.stderr)

    # ------------------------------------------------------------------
    # 5. Generate shim hpp/cpp
    # ------------------------------------------------------------------
    print("\nGenerating shim files:")
    shim_hpp = generate_shim_hpp(desc)
    shim_cpp = generate_shim_cpp(desc)
    _write_file(output_dir / f"{ns}_shim.hpp", shim_hpp, dry_run=dry_run)
    _write_file(output_dir / f"{ns}_shim.cpp", shim_cpp, dry_run=dry_run)
    generated_sources.append(f"{ns}_shim.cpp")

    # ------------------------------------------------------------------
    # 6. Generate adapter hpp/cpp
    # ------------------------------------------------------------------
    print("\nGenerating adapter files:")
    adapter_hpp = generate_adapter_hpp(desc)
    adapter_cpp = generate_adapter_cpp(desc, setup_source=setup_content, def_content=def_content,
                                       load_source=load_content, devsup_source=devsup_content,
                                       acld_source=acld_content, noi_source=noi_content,
                                       trunc_source=trunc_content)
    _write_file(output_dir / f"{ns}_device.hpp", adapter_hpp, dry_run=dry_run)
    _write_file(output_dir / f"{ns}_device.cpp", adapter_cpp, dry_run=dry_run)
    generated_sources.append(f"{ns}_device.cpp")

    # ------------------------------------------------------------------
    # 6b. Generate model card if model_types defined
    # ------------------------------------------------------------------
    if desc.model_types:
        print("\nGenerating model card files:")
        mc_hpp = generate_model_card_hpp(desc)
        mc_cpp = generate_model_card_cpp(desc)
        _write_file(output_dir / f"{ns}_model_card.hpp", mc_hpp, dry_run=dry_run)
        _write_file(output_dir / f"{ns}_model_card.cpp", mc_cpp, dry_run=dry_run)
        generated_sources.append(f"{ns}_model_card.cpp")

    # ------------------------------------------------------------------
    # 6c. Generate parser integration helper
    # ------------------------------------------------------------------
    if hasattr(desc, 'model_types') and desc.model_types:
        print("\nGenerating parser integration helper:")
        parser_hpp = generate_parser_hpp(desc)
        _write_file(output_dir / f"{ns}_parser.hpp", parser_hpp, dry_run=dry_run)

    # ------------------------------------------------------------------
    # 7. Generate CMakeLists.txt
    # ------------------------------------------------------------------
    print("\nGenerating CMakeLists.txt:")
    cmake_txt = generate_cmake(desc, generated_sources)
    _write_file(output_dir / "CMakeLists.txt", cmake_txt, dry_run=dry_run)

    # ------------------------------------------------------------------
    # 8. Validate migration
    # ------------------------------------------------------------------
    print("\nValidation:")
    if setup_content and load_content:
        issues = validate_migration(setup_content, load_content, desc.prefix)
        for issue in issues:
            print(f"  {issue}")
    else:
        print("  SKIP: setup or load file not available for validation")

    # ------------------------------------------------------------------
    # 9. Generate test scaffolding (optional)
    # ------------------------------------------------------------------
    if args.gen_tests:
        test_dir = args.test_dir if args.test_dir else output_dir.parent.parent.parent / "tests" / "devices" / ns
        # Circuit files go into the shared tests/circuits/ directory
        project_root = output_dir.parent.parent.parent if args.test_dir is None else args.test_dir.parent.parent
        circuits_dir = project_root / "tests" / "circuits"

        print(f"\nGenerating test scaffolding in {test_dir}:")
        _write_file(test_dir / "CMakeLists.txt", generate_test_cmake(desc), dry_run=dry_run)
        _write_file(test_dir / f"test_{ns}_compare.cpp", generate_test_compare(desc), dry_run=dry_run)

        # Generate circuit files into shared circuits directory
        cir_files = generate_circuits(desc)
        print(f"\nGenerating {len(cir_files)} test circuit(s) in {circuits_dir}:")
        if not dry_run:
            circuits_dir.mkdir(parents=True, exist_ok=True)
        for cir_name, cir_content in cir_files.items():
            _write_file(circuits_dir / cir_name, cir_content, dry_run=dry_run)

    print("\nDone.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
