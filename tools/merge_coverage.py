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


def fields(row, names, optional=''):
    require(type(row) is dict and set(names.split()) <= row.keys() <= set((names + ' ' + optional).split()),
            'unexpected or missing fields')


def int32(n):
    require(type(n) is int and -(1 << 31) <= n < (1 << 31), f'invalid int {n!r}')
    return n


def text(s):
    require(isinstance(s, str), f'invalid text {s!r}')
    return s


# Options that only shape reports, written when not the defaults (19.7).
ITEM_OPTIONS = 'goal comment cross_num_print_missing'
DEFAULTS = dict(goal=100, comment='', cross_num_print_missing=0)


def options(row, names):
    return tuple((name, (text if name == 'comment' else int32)(row.get(name, DEFAULTS[name])))
                 for name in names.split())


def written(pairs):
    return {name: value for name, value in pairs if value != DEFAULTS[name]}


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
    options: tuple = ()

    @classmethod
    def read(cls, row, empty=False):
        require(row['kind'] in ('coverpoint-bin', 'cross-bin', 'coverpoint-default-bin'),
                'unknown functional bin kind')
        # A default bin belongs to its point, outside the point's coverage.
        kind = 'coverpoint-bin' if row['kind'] == 'coverpoint-default-bin' else row['kind']
        require(isinstance(row['label'], str), 'invalid item label')
        loc = row['source']
        require(type(loc) is list and len(loc) == 3, 'invalid source location')
        return cls(kind, row['label'], (uint(loc[0]), uint(loc[1], minimum=1),
                   uint(loc[2], minimum=1)), uint(row['bins'], limit=0) if empty else uint(row['bins'], minimum=1),
                   uint(row['at_least'], minimum=1), uint(row['weight']), options(row, ITEM_OPTIONS))


@dataclass
class Item:
    definition: Definition
    hits: dict = field(default_factory=dict)
    defaults: dict = field(default_factory=dict)


@dataclass
class Instance:
    name: str
    count: int
    weight: int
    options: tuple = ()
    items: dict = field(default_factory=dict)

    def catalog(self):
        require(len(self.items) == self.count, 'incomplete point catalog')
        result = tuple((self.items[i].definition, len(self.items[i].defaults))
                       for i in range(self.count))
        for item in self.items.values():
            require(len(item.hits) == item.definition.bins, 'incomplete bin catalog')
            bins = item.definition.bins
            require(sorted(item.defaults) == list(range(bins, bins + len(item.defaults))),
                    'incomplete default bin catalog')
        return self.name, self.weight, self.options, result

    def percentage(self):
        weighted = 0.0
        weights = 0
        for i in range(self.count):
            item = self.items[i]
            d = item.definition
            if not d.bins:
                continue
            covered = sum(n >= d.threshold for n in item.hits.values())
            weighted += d.weight * (100.0 * covered / d.bins)
            weights += d.weight
        return weighted / weights if weights else (0.0 if self.weight else 100.0)


def read(path):
    try:
        with path.open(encoding='utf-8') as stream:
            doc = json.load(stream, object_pairs_hook=unique_members)
        fields(doc, 'schema definitions design instances points unmeasured directives')
        require(doc['schema'] == SCHEMA and doc['definitions'] == VERSION, 'incompatible coverage definitions')
        require(isinstance(doc['design'], str) and re.fullmatch('[0-9a-f]{64}', doc['design']),
                'invalid design identity')
        require(all(type(doc[key]) is list for key in ('unmeasured', 'instances', 'points', 'directives')),
                'invalid functional coverage arrays')
        instances = {}
        for row in doc['instances']:
            require(type(row) is dict, 'invalid instance')
            fields(row, 'id type items percentage', 'weight name goal comment')
            if 'weight' in row:
                uint(row['weight'], limit=0)
            if 'name' in row:
                require(text(row['name']), 'invalid instance name')
            key = identity(row['id'])
            require(key not in instances, 'duplicate instance')
            require(isinstance(row['type'], str) and row['type'], 'invalid covergroup type')
            require(type(row['percentage']) in (float, int) and 0 <= row['percentage'] <= 100,
                    'invalid instance percentage')
            instances[key] = Instance(row['type'], uint(row['items'], minimum=1), row.get('weight', 1),
                                      (('name', row.get('name', '')),) + options(row, 'goal comment'))
        defaults = []
        for row in doc['points']:
            fields(row, 'instance point bin kind label source bins at_least weight hits', ITEM_OPTIONS)
            key = identity(row['instance'])
            require(key in instances, 'bin of unknown instance')
            instance = instances[key]
            point = uint(row['point'], instance.count - 1)
            if row['kind'] == 'coverpoint-default-bin':
                defaults.append((instance, point, row))
                continue
            definition = Definition.read(row)
            item = instance.items.get(point)
            if item is None:
                item = instance.items[point] = Item(definition)
            require(item.definition == definition, 'inconsistent point definition')
            ordinal = uint(row['bin'], definition.bins - 1)
            require(ordinal not in item.hits, 'duplicate bin')
            item.hits[ordinal] = uint(row['hits'], U64)
        for row in doc['unmeasured']:
            fields(row, 'instance point kind label source bins at_least weight reason', ITEM_OPTIONS)
            require(row['reason'] == 'no-bins', 'unknown unmeasured reason')
            key = identity(row['instance'])
            require(key in instances, 'item of unknown instance')
            instance = instances[key]
            point = uint(row['point'], instance.count - 1)
            require(point not in instance.items, 'duplicate empty item')
            instance.items[point] = Item(Definition.read(row, empty=True))
        for instance, point, row in defaults:
            item = instance.items.get(point)
            require(item is not None, 'default bin of unknown point')
            require(item.definition == Definition.read(row, empty=item.definition.bins == 0),
                    'inconsistent point definition')
            ordinal = uint(row['bin'], U32)
            require(ordinal >= item.definition.bins and ordinal not in item.defaults,
                    'duplicate or misplaced default bin')
            item.defaults[ordinal] = uint(row['hits'], U64)
        return doc['design'], instances, directives(doc['directives'])
    except (ValueError, RecursionError) as error:
        raise ValueError(f'{path}: {error}') from error


# The counts of each kind of cover statement (16.14.3).
COVER_COUNTS = {'cover-property': ('attempts', 'successes', 'vacuous'),
                'cover-sequence': ('attempts', 'matches')}


def directives(rows):
    """The rows of cover statements, by name and source: kind and counts."""
    result = {}
    for row in rows:
        require(type(row) is dict and row.get('kind') in COVER_COUNTS, 'invalid cover statement')
        counts = COVER_COUNTS[row['kind']]
        fields(row, 'kind name source ' + ' '.join(counts))
        require(isinstance(row['name'], str) and row['name'], 'invalid cover statement name')
        source = row['source']
        require(type(source) is list and len(source) == 3, 'invalid cover statement source')
        key = (row['name'], tuple(uint(n) for n in source))
        require(key not in result, 'duplicate cover statement')
        result[key] = (row['kind'], [uint(row[name], U64) for name in counts])
    return result


def merge(paths):
    design = None
    catalogs = {}
    totals = {}
    covers = {}
    for path in paths:
        incoming, instances, rows = read(path)
        if design is None:
            design = incoming
        require(design == incoming, f'{path}: incompatible design identity')
        # The union of cover statements; one absent from a file adds zero.
        for key, (kind, counts) in rows.items():
            have = covers.setdefault(key, (kind, [0] * len(counts)))
            require(have[0] == kind, f'{path}: incompatible cover statement')
            for i, count in enumerate(counts):
                have[1][i] = uint(have[1][i] + count, U64)
        for key, instance in instances.items():
            # Each instance has its own bins and options (19.3, 19.7).
            catalog = instance.catalog()
            require(catalogs.setdefault(key, catalog) == catalog, f'{path}: incompatible item catalog')
            if key not in totals:
                totals[key] = instance
                continue
            for point, item in instance.items.items():
                hits = totals[key].items[point].hits
                for ordinal, count in item.hits.items():
                    hits[ordinal] = uint(hits[ordinal] + count, U64)
                extra = totals[key].items[point].defaults
                for ordinal, count in item.defaults.items():
                    extra[ordinal] = uint(extra[ordinal] + count, U64)
    result = dict(schema=SCHEMA, definitions=VERSION, design=design, instances=[], points=[], unmeasured=[],
                  directives=[])
    for (name, source), (kind, counts) in sorted(covers.items()):
        result['directives'].append(dict(kind=kind, name=name, source=list(source),
                                         **dict(zip(COVER_COUNTS[kind], counts))))
    for key, instance in sorted(totals.items()):
        entry = dict(id=key, type=instance.name, items=instance.count, percentage=instance.percentage())
        if not instance.weight:
            entry['weight'] = 0
        name = dict(instance.options)['name']
        if name:
            entry['name'] = name
        entry.update(written(instance.options[1:]))
        result['instances'].append(entry)
        for point, item in sorted(instance.items.items()):
            d = item.definition
            if not d.bins:
                result['unmeasured'].append(dict(instance=key, point=point, kind=d.kind, label=d.label,
                                                 source=d.source, bins=0, at_least=d.threshold,
                                                 weight=d.weight, **written(d.options), reason='no-bins'))
            for ordinal, count in sorted(item.hits.items()):
                result['points'].append(dict(instance=key, point=point, bin=ordinal, kind=d.kind, label=d.label,
                                             source=d.source, bins=d.bins, at_least=d.threshold,
                                             weight=d.weight, **written(d.options), hits=count))
            for ordinal, count in sorted(item.defaults.items()):
                result['points'].append(dict(instance=key, point=point, bin=ordinal,
                                             kind='coverpoint-default-bin', label=d.label,
                                             source=d.source, bins=d.bins, at_least=d.threshold,
                                             weight=d.weight, **written(d.options), hits=count))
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
