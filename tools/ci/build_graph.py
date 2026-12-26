# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Divide the browser's compile commands among several machines.

Reads the Ninja files that GN wrote, without running Ninja. A build has three
steps: one machine makes every generated file that the compile commands read,
several machines then compile a share of the objects each, and one machine
links. Objects that need a large tool from this same build, such as V8's
snapshot, wait for the last step.
"""

import re

GRAPH = 'krypton_split.ninja'
GENERATED = 'krypton_generated'
PART = 'krypton_part'

_COMPILE = re.compile(r'(?:^|_)(?:cc|cxx|objc|objcxx|asm)$')
_LINK = re.compile(r'(?:^|_)(?:link|solink|solink_module)$')
# Nearly every object needs protoc (325 objects) and its like; a tool linked from
# more objects than this, such as mksnapshot, serves only a handful.
_LARGE_TOOL = 1200
_ESCAPE = re.compile(r'\$(.)')
_WORD = re.compile(r'(?:[^\s$]|\$.)+')


class Edge:
    __slots__ = ('rule', 'outputs', 'inputs', 'order_only')

    def __init__(self, rule, outputs, inputs, order_only):
        self.rule = rule
        self.outputs = outputs
        self.inputs = inputs
        self.order_only = order_only

    @property
    def compiles(self):
        return bool(_COMPILE.search(self.rule))


def _words(text):
    words = _WORD.findall(text) if '$' in text else text.split()
    return [_ESCAPE.sub(r'\1', word) if '$' in word else word for word in words]


def _parse_edge(line):
    # GN escapes a colon inside a name, so the first plain one ends the outputs.
    end = line.index(':')
    while line[end - 1] == '$':
        end = line.index(':', end + 1)
    outputs = [word for word in _words(line[len('build '):end]) if word != '|']
    rule, _, rest = line[end + 1:].strip().partition(' ')
    rest = rest.partition(' |@ ')[0]
    needed, _, order_only = f' {rest}'.partition(' || ')
    return Edge(rule, outputs, [word for word in _words(needed) if word != '|'],
                _words(order_only))


class Graph:
    """The edges of a configured build, by the name of each output."""

    def __init__(self, folder):
        self._folder = folder
        self._producer = {}
        self._read('build.ninja')

    def _read(self, first):
        pending = [first]
        while pending:
            text = (self._folder / pending.pop()).read_text(encoding='utf-8')
            for line in text.replace('$\n', ' ').split('\n'):
                if line.startswith('build '):
                    edge = _parse_edge(line)
                    for output in edge.outputs:
                        self._producer[output] = edge
                elif line.startswith(('subninja ', 'include ')):
                    pending.append(_words(line)[1])

    def _producers(self, names):
        return [self._producer[name] for name in names if name in self._producer]

    def _reach(self, edges, follow):
        """Every edge reachable from edges through follow(edge)'s files."""
        found = dict.fromkeys(edges)
        pending = list(found)
        while pending:
            for edge in self._producers(follow(pending.pop())):
                if edge not in found:
                    found[edge] = None
                    pending.append(edge)
        return found

    def _large_tools(self, edges):
        def linked(edge):
            return () if edge.compiles else edge.inputs

        for edge in edges:
            if _LINK.search(edge.rule) and \
                    sum(item.compiles for item in self._reach([edge], linked)) > _LARGE_TOOL:
                yield edge

    def _behind(self, edges, tools):
        """The edges that need one of tools, directly or not."""
        users = {}
        for edge in edges:
            for producer in self._producers((*edge.inputs, *edge.order_only)):
                users.setdefault(producer, []).append(edge)
        found = dict.fromkeys(tools)
        pending = list(found)
        while pending:
            for edge in users.get(pending.pop(), ()):
                if edge not in found:
                    found[edge] = None
                    pending.append(edge)
        return found

    def split(self, targets):
        """(generated files to make first, objects to share), both sorted."""
        def everything(edge):
            return (*edge.inputs, *edge.order_only)

        needed = self._reach(self._producers(targets), everything)
        late = self._behind(needed, self._large_tools(needed))
        compiles = [edge for edge in needed if edge.compiles and edge not in late]
        generated = {name for edge in compiles for name in everything(edge)
                     if name in self._producer}
        # Small tools of the build itself are compiled on the way.
        first = self._reach(self._producers(generated), everything)
        objects = {edge.outputs[0] for edge in compiles if edge not in first}
        return sorted(generated), sorted(objects)


def share(objects, folder, part, count):
    """Part number part of count: files that are missing are shared evenly."""
    missing = [name for name in objects if not (folder / name).exists()]
    missing_names = set(missing)
    present = [name for name in objects if name not in missing_names]
    return missing[part - 1::count] + present[part - 1::count], len(missing)


def write_target(folder, target, names):
    """Write a graph that adds target for names, and return the file's name."""
    def escape(name):
        return re.sub(r'([$: ])', r'$\1', name)

    lines = ['include build.ninja', f'build {target}: phony $']
    lines += [f'    {escape(name)} $' for name in names[:-1]]
    lines += [f'    {escape(names[-1])}', '']
    (folder / GRAPH).write_text('\n'.join(lines), encoding='utf-8', newline='\n')
    return GRAPH
