#!/usr/bin/env python3
"""Reproduce fixed paired benchmark fixtures; --check never modifies files.

The static DC families preserve bench_solver_throughput.cpp's full population
and electrical topology. Dynamic grids are synthetic coverage, not research use.
"""
import argparse
import hashlib
import json
from pathlib import Path

MESH_SIDES = (10, 32, 71, 141)  # lround(sqrt(100, 1000, 5000, 20000))
LADDER_STAGES = (100, 1000, 5000, 20000)
DYNAMIC_SIDES = (8, 24, 48)
# Transistor-level BSIM-class families (declared 2026-11-09, before any timing).
# Model cards are copied from cards that already pass the device-level reference
# tests; BSIM4 cards pin version=4.7 so both engines instantiate the same model.
INVERTER_CHAIN_STAGES = (8, 32)
MOS_MODELS = ('bsim4', 'bsim3')
BSIM3_CARD = """.model NMOD NMOS LEVEL=49 VERSION=3.3 TNOM=27
+ TOX=9E-9 VTH0=0.5 K1=0.53 K2=-0.03
+ NCH=2.3E17 NSUB=1E16
+ U0=300 VSAT=1.5E5
+ UA=-1.4E-9 UB=2.3E-18 UC=-4.6E-11
+ RDSW=200 PRWG=0.5 PRWB=0.2
+ WR=1 WINT=5E-9 LINT=2E-8
+ DWG=-2E-8 DWB=1E-8
+ VOFF=-0.1 NFACTOR=1.5 ETA0=0.08 ETAB=-0.07
+ DSUB=0.56 PCLM=1.3 PDIBLC1=0.39 PDIBLC2=0.0086
+ DROUT=0.56 PSCBE1=4.24E8 PSCBE2=1E-5 PVAG=0.1
+ DELTA=0.01 ALPHA0=0 BETA0=30
+ CGSO=2.4E-10 CGDO=2.4E-10 CGBO=1E-11
.model PMOD PMOS LEVEL=49 VERSION=3.3 TNOM=27
+ TOX=9E-9 VTH0=-0.5 K1=0.53 K2=-0.03
+ NCH=2.3E17 NSUB=1E16
+ U0=150 VSAT=1.2E5
+ UA=-1.4E-9 UB=2.3E-18 UC=-4.6E-11
+ RDSW=400 PRWG=0.5 PRWB=0.2
+ WR=1 WINT=5E-9 LINT=2E-8
+ DWG=-2E-8 DWB=1E-8
+ VOFF=-0.1 NFACTOR=1.5 ETA0=0.08 ETAB=-0.07
+ DSUB=0.56 PCLM=1.3 PDIBLC1=0.39 PDIBLC2=0.0086
+ DROUT=0.56 PSCBE1=4.24E8 PSCBE2=1E-5 PVAG=0.1
+ DELTA=0.01 ALPHA0=0 BETA0=30
+ CGSO=2.4E-10 CGDO=2.4E-10 CGBO=1E-11"""
BSIM4_CARD = """.model NMOD NMOS LEVEL=14 VERSION=4.7 VTH0=0.4 U0=0.04 TOXE=2e-9
.model PMOD PMOS LEVEL=14 VERSION=4.7 VTH0=-0.4 U0=0.02 TOXE=2e-9"""
MOS_CARDS = {'bsim4': BSIM4_CARD, 'bsim3': BSIM3_CARD}


def resistor_mesh(side):
    lines = [f'* 2D resistor mesh {side}x{side}', 'Vin n0_0 0 DC 1']
    def node(x, y):
        return '0' if x == side-1 and y == side-1 else f'n{x}_{y}'
    count = 0
    for y in range(side):
        for x in range(side):
            for dx, dy in ((1, 0), (0, 1)):
                if x+dx < side and y+dy < side:
                    lines.append(f'R{count} {node(x,y)} {node(x+dx,y+dy)} 1k')
                    count += 1
    return '\n'.join(lines+['.op', '.end', ''])


def diode_ladder(stages):
    lines = [f'* diode ladder, {stages} stages', '.model DMOD D(IS=1e-14 N=1.0)',
             'Vin in 0 DC 5', 'Rin in n0 1k']
    for i in range(stages):
        lines += [f'D{i} n{i} n{i+1} DMOD', f'Rs{i} n{i+1} 0 10k']
    return '\n'.join(lines+['.op', '.end', ''])


def dynamic_grid(side, nonlinear):
    lines = [f'* synthetic {"diode_rc" if nonlinear else "rc"} grid {side}x{side}',
             'V1 in 0 DC 0.8 AC 1 PULSE(0.2 0.8 0 10u 10u 50u 100u)',
             'Rfeed in n0_0 1k']
    if nonlinear:
        lines.append('.model DGRID D(IS=1e-12 N=1.2 RS=2 CJO=1p M=0.4 TT=1n)')
    def node(x, y):
        return 'out' if x == side//2 and y == side//2 else f'n{x}_{y}'
    for y in range(side):
        for x in range(side):
            n = node(x, y)
            if x+1 < side: lines.append(f'Rh{x}_{y} {n} {node(x+1,y)} 1k')
            if y+1 < side: lines.append(f'Rv{x}_{y} {n} {node(x,y+1)} 1k')
            lines.append(f'C{x}_{y} {n} 0 1n')
            if nonlinear: lines.append(f'D{x}_{y} {n} 0 DGRID')
    lines += [f'Rreturn {node(side-1,side-1)} 0 1k', '.op', '.end', '']
    return '\n'.join(lines)


def inverter_chain(model, stages):
    """PULSE-driven CMOS inverter chain (not a free-running oscillator).

    The low rail sits at 0.3 V (VSS) and 10 k bleed resistors keep both supply
    branch currents far above the 1e-9 comparison floor. Without them, node
    voltages and supply currents rest at nV/nA leakage levels that no two
    engines reproduce to 1e-3 (first candidate, see docs/benchmark-methods.md).
    Slow 1 ns edges and a 20 ps step keep the pointwise grid-interpolation
    error of the fixed comparison far below its threshold.
    """
    lines = [f'* {model.upper()} CMOS inverter chain, {stages} stages', 'VDD vdd 0 DC 1.8',
             'VSS vss 0 DC 0.3', 'RB vdd vss 10k',
             'VIN n0 0 DC 0.3 PULSE(0.3 1.8 2n 1n 1n 20n 50n)']
    for i in range(stages):
        lines += [f'MP{i} n{i+1} n{i} vdd vdd PMOD W=2u L=100n',
                  f'MN{i} n{i+1} n{i} vss vss NMOD W=1u L=100n',
                  f'CL{i} n{i+1} 0 200f']
    lines += ['RIN n0 0 10k', MOS_CARDS[model], '.op', '.end', '']
    return '\n'.join(lines)


def opamp_follower(model):
    """Two-stage Miller CMOS op-amp in a unity-gain follower (closed loop)."""
    lines = [f'* {model.upper()} two-stage CMOS op-amp, unity-gain follower',
             'VDD vdd 0 DC 1.8',
             'VIN inp 0 DC 0.9 AC 1 PULSE(0.7 1.1 0.2u 100n 100n 1u 2u)',
             'RIN inp 0 10k',
             'IB vdd nb 50u',
             'M8 nb nb 0 0 NMOD W=10u L=0.5u',
             'M5 tail nb 0 0 NMOD W=20u L=0.5u',
             'M1 d1 out tail 0 NMOD W=20u L=0.5u',
             'M2 d2 inp tail 0 NMOD W=20u L=0.5u',
             'M3 d1 d1 vdd vdd PMOD W=40u L=0.5u',
             'M4 d2 d1 vdd vdd PMOD W=40u L=0.5u',
             'M6 out d2 vdd vdd PMOD W=160u L=0.5u',
             'M7 out nb 0 0 NMOD W=100u L=0.5u',
             'CC d2 z 1p', 'RZ z out 1k', 'CLOAD out 0 2p',
             MOS_CARDS[model], '.op', '.end', '']
    return '\n'.join(lines)


def fixtures():
    result = {}
    for side in MESH_SIDES:
        result[f'mesh_{side}.cir'] = resistor_mesh(side)
    for stages in LADDER_STAGES:
        result[f'diode_ladder_{stages}.cir'] = diode_ladder(stages)
    for nonlinear in (False, True):
        family = 'diode_rc_grid' if nonlinear else 'rc_grid'
        for side in DYNAMIC_SIDES:
            result[f'{family}_{side}.cir'] = dynamic_grid(side, nonlinear)
    for model in MOS_MODELS:
        for stages in INVERTER_CHAIN_STAGES:
            result[f'{model}_inv_chain_{stages}.cir'] = inverter_chain(model, stages)
        result[f'{model}_opamp_follower.cir'] = opamp_follower(model)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[1]/'tests/circuits/paired')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    contents = fixtures()
    manifest = {'schema': 1, 'generator': 'tools/generate_paired_circuits.py',
                'families': {'mesh_sides': MESH_SIDES, 'diode_ladder_stages': LADDER_STAGES,
                             'dynamic_grid_sides': DYNAMIC_SIDES,
                             'mos_models': MOS_MODELS, 'inverter_chain_stages': INVERTER_CHAIN_STAGES},
                'fixtures': {name: {'bytes': len(value.encode()), 'sha256': hashlib.sha256(value.encode()).hexdigest()}
                             for name, value in contents.items()}}
    contents['manifest.json'] = json.dumps(manifest, indent=2)+'\n'
    if not args.check:
        args.output.mkdir(parents=True, exist_ok=True)
    for name, value in contents.items():
        path = args.output/name
        if args.check:
            if not path.is_file() or path.read_bytes() != value.encode():
                raise SystemExit(f'Generated fixture differs: {path}')
        else:
            path.write_bytes(value.encode())
    print(f'{"Verified" if args.check else "Generated"} {len(contents)-1} fixed circuit fixtures')


if __name__ == '__main__':
    main()
