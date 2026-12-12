#!/usr/bin/env python3
"""Normalizers that make repeated runs of one deck comparable byte for byte.

Raw files: the header lines that change between runs are dropped and the rest
of the file, including the binary payload, is kept in order.
  neospice  src/output/raw_writer.cpp writes `Date:` for every plot.
  ngspice   frontend/outitf.c:920-923 writes `Date:` and the
            `Command: ngspice-47, Build <date>` line for every plot.
Logs: ngspice resource statistics (frontend/resource.c:156-232 and the
frontend statistics printed after them), timing lines, and the neospice
`elapsed_seconds` field and `[neospice] parse=... ms` timing line are dropped.
Every other line is kept in order.
Complex ngspice plots also have the imaginary slot of the reference column
(frequency) zeroed: ngspice writes it uninitialised (frontend/outitf.c:685-686).
"""
import argparse
import hashlib
import re
import sys
from pathlib import Path

# Header lines, by simulator, that differ between two runs of one deck.
_RAW_DROP = {
    'neospice': (b'Date:',),
    'ngspice': (b'Date:', b'Command:'),
}

# ngspice `rusage` output, frontend/resource.c:156-232.
_RESOURCE_PATTERNS = [
    r'Total (?:elapsed|CPU) time \(seconds\) = ',
    r'(?:elapsed|CPU) time since last call \(seconds\) = ',
    r'Total (?:CPU|elapsed) time: \?\?\.\?\?\? seconds\.',
    r'CPU time since last call: \?\?\.\?\?\? seconds\.',
    r'Total DRAM available = ',
    r'DRAM currently available = ',
    r'Maximum ngspice program size = ',
    r'Current ngspice program size = ',
    r'Shared ngspice pages = ',
    r'Text \(code\) pages = ',
    r'Stack = ',
    r'Library pages = ',
    r'\d+ page faults, \d+ vol \+ \d+ invol = \d+ context switches\.',
    # Front-end timing lines such as `Total analysis time (seconds) = 0.0004`.
    r'.*\btime\b.*\(seconds\)\s*=.*',
    r'\[neospice\] parse=.*ms.*',
]
_RESOURCE_RE = [re.compile(p) for p in _RESOURCE_PATTERNS]
_ELAPSED_JSON = re.compile(r'"elapsed_seconds"\s*:\s*[-+0-9.eE]+,?')


def _zero_reference_imag(payload, nvars):
    """Zero the imaginary slot of the reference column of a complex plot.

    frontend/outitf.c:685-686 writes `refValue->cValue`. For an AC plot the
    reference value is real and the 8 bytes after it are uninitialised, so they
    differ from run to run (a stack address). The slot is not data.
    """
    row = nvars * 16
    buf = bytearray(payload)
    for start in range(0, len(buf), row):
        buf[start + 8:start + 16] = bytes(8)
    return bytes(buf)


def _read_chunks(data, drop, mask_reference_imag=False):
    """Yield the kept bytes of a raw file; payload bytes are kept verbatim."""
    pos, out = 0, []
    nvars = npoints = None
    complex_flag = False
    while pos < len(data):
        end = data.find(b'\n', pos)
        if end < 0:
            out.append(data[pos:])
            break
        line = data[pos:end + 1]
        pos = end + 1
        stripped = line.rstrip(b'\r\n')
        if stripped.startswith(b'Title:'):
            nvars = npoints = None
            complex_flag = False
        if any(stripped.startswith(prefix) for prefix in drop):
            continue
        out.append(line)
        if stripped.startswith(b'Flags:'):
            complex_flag = b'complex' in stripped
        elif stripped.startswith(b'No. Variables:'):
            nvars = int(stripped.split(b':', 1)[1])
        elif stripped.startswith(b'No. Points:'):
            npoints = int(stripped.split(b':', 1)[1])
        elif stripped == b'Binary:':
            if nvars is None or npoints is None:
                raise ValueError('binary payload without variable and point counts')
            size = nvars * npoints * (16 if complex_flag else 8)
            if pos + size > len(data):
                raise ValueError('truncated binary payload')
            payload = data[pos:pos + size]
            if mask_reference_imag and complex_flag:
                payload = _zero_reference_imag(payload, nvars)
            out.append(payload)
            pos += size
    return b''.join(out)


def _normalize_raw(path, simulator):
    return _read_chunks(Path(path).read_bytes(), _RAW_DROP[simulator],
                        mask_reference_imag=simulator == 'ngspice')


def normalize_neospice_raw(path):
    """Bytes of a neospice raw file without its `Date:` lines."""
    return _normalize_raw(path, 'neospice')


def normalize_ngspice_raw(path):
    """Bytes of an ngspice raw file without `Date:` and `Command:` (build date)."""
    return _normalize_raw(path, 'ngspice')


def normalize_log(text, simulator):
    """Log text without resource statistics, timing lines or elapsed_seconds."""
    if simulator not in ('neospice', 'ngspice'):
        raise ValueError(f'unknown simulator {simulator!r}')
    kept = []
    for line in text.splitlines(keepends=True):
        body = line.rstrip('\r\n')
        if any(rx.match(body) for rx in _RESOURCE_RE):
            continue
        if simulator == 'neospice':
            replaced = _ELAPSED_JSON.sub('', body)
            if replaced != body:
                if not replaced.strip():
                    continue
                line = replaced + line[len(body):]
        kept.append(line)
    return ''.join(kept)


def sha256_hex(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kind', choices=('neospice-raw', 'ngspice-raw', 'neospice-log', 'ngspice-log'))
    parser.add_argument('path', type=Path)
    args = parser.parse_args()
    if args.kind.endswith('raw'):
        data = (normalize_neospice_raw if args.kind.startswith('neospice') else normalize_ngspice_raw)(args.path)
        sys.stdout.buffer.write(data)
    else:
        sys.stdout.write(normalize_log(args.path.read_text(errors='replace'), args.kind.split('-')[0]))


if __name__ == '__main__':
    main()
