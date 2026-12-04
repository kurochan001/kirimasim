#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Add bin hits across compatible kirimasim functional coverage files."""
import argparse
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import sys
import tempfile


U32 = (1 << 32) - 1
U64 = (1 << 64) - 1
SCHEMA = 'kirimasim.coverage/1'
VERSION = 'functional-1'


def unique_members(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate JSON member {key!r}')
        result[key] = value
    return result


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(n, limit=U32, minimum=0):
    require(type(n) is int and minimum <= n <= limit, f'invalid unsigned integer {n!r}')
    return n


def fields(row, names):
    require(type(row) is dict and row.keys() == set(names.split()), 'unexpected or missing fields')


def identity(row):
    require(type(row) is list and len(row) == 5, 'invalid instance ID')
    return (uint(row[0], 1), uint(row[1]), uint(row[2]), uint(row[3]), uint(row[4], U64))


@dataclass(frozen=True)
class Definition:
    kind: str
    label: str
    source: tuple
    bins: int
    threshold: int
    weight: int

    @classmethod
    def read(cls, row):
        require(row['kind'] in ('coverpoint-bin', 'cross-bin'), 'unknown functional bin kind')
        require(isinstance(row['label'], str), 'invalid item label')
        loc = row['source']
        require(type(loc) is list and len(loc) == 3, 'invalid source location')
        return cls(row['kind'], row['label'], (uint(loc[0]), uint(loc[1], minimum=1),
                   uint(loc[2], minimum=1)), uint(row['bins'], minimum=1),
                   uint(row['at_least'], minimum=1), uint(row['weight']))


@dataclass
class Item:
    definition: Definition
    hits: dict = field(default_factory=dict)


@dataclass
class Instance:
    name: str
    count: int
    items: dict = field(default_factory=dict)

    def catalog(self):
        require(len(self.items) == self.count, 'incomplete point catalog')
        result = tuple(self.items[i].definition for i in range(self.count))
        require(any(x.weight for x in result), 'no positive item weight')
        for item in self.items.values():
            require(len(item.hits) == item.definition.bins, 'incomplete bin catalog')
        return self.name, result

    def percentage(self):
        weighted = 0.0
        weights = 0
        for i in range(self.count):
            item = self.items[i]
            d = item.definition
            covered = sum(n >= d.threshold for n in item.hits.values())
            weighted += d.weight * (100.0 * covered / d.bins)
            weights += d.weight
        return weighted / weights


def read(path):
    try:
        with path.open(encoding='utf-8') as stream:
            doc = json.load(stream, object_pairs_hook=unique_members)
        fields(doc, 'schema definitions design instances points unmeasured')
        require(doc['schema'] == SCHEMA and doc['definitions'] == VERSION, 'incompatible coverage definitions')
        require(isinstance(doc['design'], str) and re.fullmatch('[0-9a-f]{64}', doc['design']),
                'invalid design identity')
        require(doc['unmeasured'] == [] and type(doc['instances']) is list and type(doc['points']) is list,
                'invalid functional coverage arrays')
        instances = {}
        for row in doc['instances']:
            fields(row, 'id type items percentage')
            key = identity(row['id'])
            require(key not in instances, 'duplicate instance')
            require(isinstance(row['type'], str) and row['type'], 'invalid covergroup type')
            require(type(row['percentage']) in (float, int) and 0 <= row['percentage'] <= 100,
                    'invalid instance percentage')
            instances[key] = Instance(row['type'], uint(row['items'], minimum=1))
        for row in doc['points']:
            fields(row, 'instance point bin kind label source bins at_least weight hits')
            key = identity(row['instance'])
            require(key in instances, 'bin of unknown instance')
            instance = instances[key]
            point = uint(row['point'], instance.count - 1)
            definition = Definition.read(row)
            item = instance.items.get(point)
            if item is None:
                item = instance.items[point] = Item(definition)
            require(item.definition == definition, 'inconsistent point definition')
            ordinal = uint(row['bin'], definition.bins - 1)
            require(ordinal not in item.hits, 'duplicate bin')
            item.hits[ordinal] = uint(row['hits'], U64)
        return doc['design'], instances
    except (ValueError, RecursionError) as error:
        raise ValueError(f'{path}: {error}') from error


def merge(paths):
    design = None
    catalogs = {}
    totals = {}
    for path in paths:
        incoming, instances = read(path)
        if design is None:
            design = incoming
        require(design == incoming, f'{path}: incompatible design identity')
        for key, instance in instances.items():
            catalog = instance.catalog()
            site = key[:-1]
            require(catalogs.setdefault(site, catalog) == catalog, f'{path}: incompatible item catalog')
            if key not in totals:
                totals[key] = instance
                continue
            for point, item in instance.items.items():
                hits = totals[key].items[point].hits
                for ordinal, count in item.hits.items():
                    hits[ordinal] = uint(hits[ordinal] + count, U64)
    result = dict(schema=SCHEMA, definitions=VERSION, design=design, instances=[], points=[], unmeasured=[])
    for key, instance in sorted(totals.items()):
        result['instances'].append(dict(id=key, type=instance.name, items=instance.count,
                                        percentage=instance.percentage()))
        for point, item in sorted(instance.items.items()):
            d = item.definition
            for ordinal, count in sorted(item.hits.items()):
                result['points'].append(dict(instance=key, point=point, bin=ordinal, kind=d.kind, label=d.label,
                                             source=d.source, bins=d.bins, at_least=d.threshold,
                                             weight=d.weight, hits=count))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('-o', '--output', type=Path, required=True)
    parser.add_argument('inputs', nargs='+', type=Path)
    args = parser.parse_args()
    temporary = None
    try:
        result = merge(args.inputs)
        with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=args.output.parent,
                                         prefix='.kirimasim-coverage-', delete=False) as stream:
            temporary = Path(stream.name)
            json.dump(result, stream, separators=(',', ':'), allow_nan=False)
            stream.write('\n')
        os.replace(temporary, args.output)
    except (ValueError, OSError) as error:
        print(f'coverage merge: {error}', file=sys.stderr)
        return 2
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
