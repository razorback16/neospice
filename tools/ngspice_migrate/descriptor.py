"""YAML descriptor loader for per-model migration configuration.

Each ngspice device model is described by a YAML file that lists its C
struct names, terminal list, source files, geometry parameters, etc.
:func:`load_descriptor` reads one such file and returns a validated
:class:`ModelDescriptor` dataclass which can in turn produce the
:class:`TransformerConfig` consumed by the 8-pass translator pipeline.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List

import yaml

from ngspice_migrate.transformer import TransformerConfig


# ---------------------------------------------------------------------------
# Supporting dataclasses
# ---------------------------------------------------------------------------

@dataclass
class Terminal:
    """One external terminal of the device (e.g. drain, gate, source, bulk)."""

    name: str
    field: str


@dataclass
class CleanupLinkedList:
    """An owned linked list with an explicit matching deallocator."""

    field: str       # e.g. "pSizeDependParamKnot"
    next_field: str  # e.g. "pNext"
    deallocator: str = "free"  # free for malloc; delete_array for TMALLOC/new[].

    def __post_init__(self) -> None:
        if self.deallocator not in ("free", "delete_array"):
            raise ValueError(f"Unsupported linked-list deallocator: {self.deallocator}")


@dataclass
class VersionStamp:
    """Optional version field to set in make() if not already given."""

    field: str        # e.g. "BSIM4versionGiven"
    given_field: str  # e.g. "BSIM4versionGiven"
    value: str        # e.g. "4.7.0"


@dataclass
class GeomParam:
    """One geometry parameter with an optional default value."""

    name: str
    field: str
    given: str
    default: str = ""
    always_given: bool = False


@dataclass
class ModelType:
    """SPICE model type mapping (e.g., 'nmos' → sets flag_field to flag_value)."""

    spice_name: str     # e.g. "nmos", "pmos", "d", "npn", "pnp", "njf", "pjf"
    flag_field: str     # e.g. "BSIM4v7type" — empty string if no type flag needed
    flag_value: int     # e.g. 1 for NMOS, -1 for PMOS, 0 if no flag
    has_type_given: bool = True   # True if UCB struct has a given field
    flag_given_field: str = ""    # Override given field name; defaults to flag_field + "Given"

    @property
    def given_field(self) -> str:
        """Return the UCB field name for the type-given flag."""
        return self.flag_given_field or (self.flag_field + "Given")


# ---------------------------------------------------------------------------
# Main descriptor
# ---------------------------------------------------------------------------

@dataclass
class ModelDescriptor:
    """Complete description of a single ngspice device model."""

    # Core identity ----------------------------------------------------------
    prefix: str
    neospice_name: str
    namespace: str

    # C struct names ---------------------------------------------------------
    instance_struct: str
    model_struct: str
    instance_tag: str
    model_tag: str

    # C++ replacement names --------------------------------------------------
    cpp_instance: str
    cpp_model: str

    # Generic base struct names ----------------------------------------------
    gen_instance: str = "GENinstance"
    gen_model: str = "GENmodel"

    # Terminals --------------------------------------------------------------
    terminals: List[Terminal] = field(default_factory=list)

    # State vector -----------------------------------------------------------
    state_count: int = 0
    state_base_field: str = ""

    # Linked-list / pointer fields -------------------------------------------
    next_instance_field: str = ""
    instances_field: str = ""
    next_model_field: str = ""
    model_ptr_field: str = ""
    name_field: str = ""

    # Source files (role -> filename) -----------------------------------------
    source_files: Dict[str, str] = field(default_factory=dict)
    skip_files: List[str] = field(default_factory=list)
    defines: List[str] = field(default_factory=list)

    # Feature flags ----------------------------------------------------------
    has_internal_nodes: bool = False

    # Key function names -----------------------------------------------------
    setup_function: str = ""
    temp_function: str = ""
    load_function: str = ""
    convtest_function: str = ""

    # Geometry parameters ----------------------------------------------------
    geometry: List[GeomParam] = field(default_factory=list)

    # Model types (e.g. nmos/pmos → type flag) -------------------------------
    model_types: List[ModelType] = field(default_factory=list)

    # Charge state offsets for compute_trunc() generation --------------------
    charge_states: List[int] = field(default_factory=list)

    # Matrix stamp suffix ----------------------------------------------------
    matrix_ptr_suffix: str = "Ptr"

    # Further field prefixes of matrix-stamp pointers (e.g. VDMOS also stamps
    # its body diode through VDIOxxxPtr fields) ------------------------------
    extra_stamp_prefixes: List[str] = field(default_factory=list)

    # Destructor cleanup — linked lists in model struct to free --------------
    cleanup_linked_lists: List[CleanupLinkedList] = field(default_factory=list)

    # Version stamp — set in make() if not already given ---------------------
    version_stamp: VersionStamp | None = None

    # AC load source file (e.g. "hsm2acld.c") — optional --------------------
    ac_load_file: str = ""
    ac_load_function: str = ""

    # Noise source file (e.g. "hsm2noi.c") — optional -----------------------
    noise_file: str = ""

    # Truncation source file (e.g. "hfettrunc.c") — optional ----------------
    # Its CKTterr() calls are the state list of the generated compute_trunc().
    trunc_file: str = ""

    # SPICE levels this device maps to (for test circuit generation) ---------
    levels: List[int] = field(default_factory=list)

    # Element prefix letter (M, Q, J, Z, D, etc.) — for test circuits -------
    spice_prefix: str = ""

    # -----------------------------------------------------------------------
    # Conversion to TransformerConfig
    # -----------------------------------------------------------------------

    def to_transformer_config(self) -> TransformerConfig:
        """Build a :class:`TransformerConfig` suitable for the 8-pass pipeline."""
        return TransformerConfig(
            instance_struct=self.instance_struct,
            model_struct=self.model_struct,
            instance_tag=self.instance_tag,
            model_tag=self.model_tag,
            cpp_instance=self.cpp_instance,
            cpp_model=self.cpp_model,
            gen_instance=self.gen_instance,
            gen_model=self.gen_model,
            prefix=self.prefix,
            namespace=self.namespace,
            defines=list(self.defines),
            stamp_field_pattern=(
                "(?:" + "|".join(re.escape(p) for p in [self.prefix, *self.extra_stamp_prefixes]) + ")"
                + rf"[A-Za-z0-9_]+{re.escape(self.matrix_ptr_suffix)}"),
        )


# ---------------------------------------------------------------------------
# YAML loader
# ---------------------------------------------------------------------------

_REQUIRED_FIELDS = frozenset({
    "ngspice_prefix",
    "neospice_name",
    "terminals",
    "source_files",
    "state_count",
    "state_base_field",
})


def load_descriptor(path: Path) -> ModelDescriptor:
    """Read a YAML descriptor file and return a validated :class:`ModelDescriptor`.

    Parameters
    ----------
    path:
        Path to the YAML file.  The file must contain a top-level ``model``
        mapping with at least the keys listed in :data:`_REQUIRED_FIELDS`.

    Raises
    ------
    ValueError
        If any required field is missing from the YAML.
    """
    with open(path, "r") as fh:
        raw: Dict[str, Any] = yaml.safe_load(fh)

    if "model" not in raw:
        raise ValueError(f"YAML file {path} missing top-level 'model' key")
    m: Dict[str, Any] = raw["model"]

    if m.get("migration") == "manual":
        raise ValueError(f"{path} describes a manual migration; automatic generation is unsupported")

    # Validate required fields
    missing = _REQUIRED_FIELDS - set(m.keys())
    if missing:
        raise ValueError(
            f"YAML descriptor {path} is missing required field(s): "
            + ", ".join(sorted(missing))
        )

    prefix = m["ngspice_prefix"]
    neospice_name = m["neospice_name"]
    namespace = m.get("neospice_namespace", neospice_name)

    terminals = [
        Terminal(name=t["name"], field=t["field"]) for t in m["terminals"]
    ]

    geometry = [
        GeomParam(
            name=g["name"],
            field=g["field"],
            given=g["given"],
            default=str(g.get("default", "")),
            always_given=bool(g.get("always_given", False)),
        )
        for g in m.get("geometry", [])
    ]

    cleanup_linked_lists = [
        CleanupLinkedList(field=c["field"], next_field=c["next_field"],
                          deallocator=c.get("deallocator", "free"))
        for c in m.get("cleanup_linked_lists", [])
    ]

    version_stamp_raw = m.get("version_stamp")
    version_stamp = None
    if version_stamp_raw:
        version_stamp = VersionStamp(
            field=version_stamp_raw["field"],
            given_field=version_stamp_raw["given_field"],
            value=str(version_stamp_raw["value"]),
        )

    model_types = [
        ModelType(
            spice_name=mt["spice_name"],
            flag_field=mt.get("flag_field", ""),
            flag_value=int(mt.get("flag_value", 0)),
            has_type_given=mt.get("has_type_given", True),
            flag_given_field=mt.get("flag_given_field", ""),
        )
        for mt in m.get("model_types", [])
    ]

    charge_states = [int(cs) for cs in m.get("charge_states", [])]

    return ModelDescriptor(
        prefix=prefix,
        neospice_name=neospice_name,
        namespace=namespace,
        instance_struct=m.get("instance_struct", f"{prefix}instance"),
        model_struct=m.get("model_struct", f"{prefix}model"),
        instance_tag=m.get("instance_tag", f"s{prefix}instance"),
        model_tag=m.get("model_tag", f"s{prefix}model"),
        cpp_instance=m.get("cpp_instance", f"{prefix}Instance"),
        cpp_model=m.get("cpp_model", f"{prefix}Model"),
        gen_instance=m.get("gen_instance", "GENinstance"),
        gen_model=m.get("gen_model", "GENmodel"),
        terminals=terminals,
        state_count=int(m["state_count"]),
        state_base_field=m["state_base_field"],
        next_instance_field=m.get("next_instance_field", ""),
        instances_field=m.get("instances_field", ""),
        next_model_field=m.get("next_model_field", ""),
        model_ptr_field=m.get("model_ptr_field", ""),
        name_field=m.get("name_field", ""),
        source_files=dict(m["source_files"]),
        skip_files=list(m.get("skip_files", [])),
        defines=list(m.get("defines", [])),
        has_internal_nodes=bool(m.get("has_internal_nodes", False)),
        setup_function=m.get("setup_function", ""),
        temp_function=m.get("temp_function", ""),
        load_function=m.get("load_function", ""),
        convtest_function=m.get("convtest_function", ""),
        geometry=geometry,
        model_types=model_types,
        charge_states=charge_states,
        matrix_ptr_suffix=m.get("matrix_ptr_suffix", "Ptr"),
        extra_stamp_prefixes=list(m.get("extra_stamp_prefixes", [])),
        cleanup_linked_lists=cleanup_linked_lists,
        version_stamp=version_stamp,
        ac_load_file=m.get("ac_load_file", ""),
        ac_load_function=m.get("ac_load_function", ""),
        noise_file=m.get("noise_file", ""),
        trunc_file=m.get("trunc_file", ""),
        levels=[int(x) for x in m.get("levels", [])],
        spice_prefix=m.get("spice_prefix", ""),
    )
