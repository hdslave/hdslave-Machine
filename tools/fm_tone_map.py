#!/usr/bin/env python3
"""Translate Digitone ratio, harmonic and optional envelope fields to Machine FM Tone controls.

A steps from https://www.elektronauts.com/t/digitone-question-list-of-ratio-multipliers/50691
HARM's midpoint is inferred from the 37..89 range in the reference bank.
Use decoded patch values including HARM's fractional fine adjustment.
"""
import argparse
import json
from pathlib import Path
import re

A_RATIOS = tuple(i / 4 for i in range(1, 21)) + tuple(i / 2 for i in range(11, 21)) + tuple(range(11, 17))


def machine_ratios():
    source = (Path(__file__).resolve().parents[1] / 'src/params.h').read_text()
    body = re.search(r'float ratioTable\[\]\s*=\s*\{([^}]+)\}', source).group(1)
    return tuple(float(number.strip().rstrip('f')) for number in body.split(','))


def envelope_modes(a_trig=None, b_trig=None):
    """Digitone ATRG/BTRG off means gated. Omit missing fields for old patches."""
    modes = {}
    for param, trig in ((228, a_trig), (229, b_trig)):
        if trig is None:
            continue
        if trig not in (0, 1):
            raise ValueError('Operator trigger must be 0 or 1')
        modes[param] = 1 - int(trig)
    return modes


def controls(a_index, harm, a_trig=None, b_trig=None):
    if not 0 <= a_index < len(A_RATIOS) or a_index != int(a_index):
        raise ValueError('A index must be an integer between 0 and 35')
    if not 37 <= harm <= 89:
        raise ValueError('HARM must be between 37 and 89')
    ratio = A_RATIOS[int(a_index)]
    table = machine_ratios()
    # Keep existing coarse positions. V2 adds the difference before detune.
    index = min(range(len(table)), key=lambda i: abs(ratio - table[i]))
    offset = ratio - table[index]
    result = {3: index / (len(table) - 1), 5: 0.5 + (harm - 63) / 52,
              **envelope_modes(a_trig, b_trig)}
    if offset:
        result[239] = offset
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('a_index', type=int, help='zero-based operator A step')
    parser.add_argument('harm', type=float, help='HARM word divided by 256')
    parser.add_argument('--a-trig', type=int, choices=(0, 1), help='ATRG (0 for gate, 1 for trigger)')
    parser.add_argument('--b-trig', type=int, choices=(0, 1), help='BTRG (0 for gate, 1 for trigger)')
    args = parser.parse_args()
    try:
        print(json.dumps(controls(args.a_index, args.harm, args.a_trig, args.b_trig)))
    except ValueError as error:
        parser.error(str(error))
