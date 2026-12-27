#!/usr/bin/env python3
"""Translate two Digitone patch fields to normalized Machine FM Tone controls.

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


def controls(a_index, harm):
    if not 0 <= a_index < len(A_RATIOS) or a_index != int(a_index):
        raise ValueError('A index must be an integer between 0 and 35')
    if not 37 <= harm <= 89:
        raise ValueError('HARM must be between 37 and 89')
    ratio = A_RATIOS[int(a_index)]
    table = machine_ratios()
    if ratio not in table:
        raise ValueError(f'Machine has no exact {ratio:g}x A ratio')
    return {3: table.index(ratio) / (len(table) - 1), 5: 0.5 + (harm - 63) / 52}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('a_index', type=int, help='zero-based operator A step')
    parser.add_argument('harm', type=float, help='HARM word divided by 256')
    args = parser.parse_args()
    try:
        print(json.dumps(controls(args.a_index, args.harm)))
    except ValueError as error:
        parser.error(str(error))
