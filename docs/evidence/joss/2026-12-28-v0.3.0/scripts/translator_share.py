#!/usr/bin/env python3
"""Count how much of the committed device code is unchanged translator output.

Regenerates every device that tools/ngspice_migrate handles from the ngspice 47
source and compares it with src/devices. The total is every .cpp, .hpp and .h file
of the device's directory, whether the tool generates it or not. Lines are compared
after whitespace is collapsed; blank lines are dropped.

Usage: translator_share.py REPO OUT.json
"""
import concurrent.futures, json, pathlib, re, subprocess, sys, tempfile

repo = pathlib.Path(sys.argv[1]).resolve()
source = repo / "third_party/ngspice47-reference/source/src/spicelib/devices"
folder = {"bsim3soidd": "bsim3soi_dd", "bsim3soifd": "bsim3soi_fd", "bsim3soipd": "bsim3soi_pd"}
# The descriptor of HiSIM_HV 2 has file names that ngspice 47 does not use.
left_out = {"hisimhv": "ngspice 47 names its source files differently"}


def lines(path):
    text = path.read_text(errors="replace").splitlines()
    return [re.sub(r"\s+", " ", l).strip() for l in text if l.strip()]


def unchanged(a, b):
    with tempfile.TemporaryDirectory() as d:
        x, y = pathlib.Path(d, "a"), pathlib.Path(d, "b")
        x.write_text("\n".join(a) + "\n"); y.write_text("\n".join(b) + "\n")
        r = subprocess.run(["diff", "--unchanged-line-format=%L", "--old-line-format=",
                            "--new-line-format=", x, y], capture_output=True, text=True)
        return r.stdout.count("\n")


def device(descriptor):
    name = descriptor.stem
    if name in left_out:
        return name, {"skipped": left_out[name]}
    with tempfile.TemporaryDirectory() as d:
        r = subprocess.run([sys.executable, "-B", "-m", "ngspice_migrate", descriptor,
                            source / folder.get(name, name), d],
                           cwd=repo / "tools", capture_output=True, text=True)
        if r.returncode:
            return name, {"skipped": r.stderr.strip().splitlines()[-1].split("/")[-1]}
        out = {"committed": 0, "in_generated_files": 0, "unchanged": 0, "not_generated": {}}
        for f in sorted((repo / "src/devices" / name).iterdir()):
            if f.suffix not in (".cpp", ".hpp", ".h"):
                continue
            have = lines(f); out["committed"] += len(have)
            made = pathlib.Path(d, f.name)
            if made.is_file():
                out["in_generated_files"] += len(have)
                out["unchanged"] += unchanged(lines(made), have)
            else:
                out["not_generated"][f.name] = len(have)
        return name, out


with concurrent.futures.ThreadPoolExecutor(8) as pool:
    result = dict(pool.map(device, sorted((repo / "tools/descriptors").glob("*.yaml"))))
done = [v for v in result.values() if "skipped" not in v]
total = {k: sum(v[k] for v in done) for k in ("committed", "in_generated_files", "unchanged")}
total |= {"devices": len(done), "share_of_all": round(total["unchanged"] / total["committed"], 4),
          "share_of_generated_files": round(total["unchanged"] / total["in_generated_files"], 4)}
json.dump({"total": total, "devices": result}, open(sys.argv[2], "w"), indent=1)
print(json.dumps(total))
