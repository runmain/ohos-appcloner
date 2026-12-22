#!/usr/bin/env python3
"""Read actual dumpsys Activity view trees and DockPadding runtime observations."""
import argparse
import json
from pathlib import Path
import re
import struct


def geometry(path):
    text = path.read_text()
    if 'com.baidu.baidumaps.MapsActivity' not in text or 'mResumed=true' not in text:
        raise ValueError('MapsActivity must be resumed: ' + str(path))
    views, parents = {}, []
    pattern = re.compile(r'^(\s+)([\w.$]+)\{.*?\s(-?\d+),(-?\d+)-(-?\d+),(-?\d+)(?:\s|\})')
    for line in text.splitlines():
        match = pattern.match(line)
        if not match:
            continue
        indent = len(match[1])
        while parents and parents[-1][0] >= indent:
            parents.pop()
        bounds = [int(match[i]) for i in range(3, 7)]
        if parents:
            parent = parents[-1][1]
            bounds = [bounds[0] + parent[0], bounds[1] + parent[1],
                      bounds[2] + parent[0], bounds[3] + parent[1]]
        parents.append((indent, bounds))
        resource = re.search(r'\b((?:android|app):id/\w+)', line)
        if resource:
            views.setdefault(resource[1], bounds)
        if match[2].endswith('.DecorView'):
            views['decor'] = bounds
    for name in ['decor', 'android:id/content', 'app:id/stack_root',
                 'app:id/home_bottom_container', 'app:id/home_bottom_left_container']:
        if name not in views:
            raise ValueError('Missing main-map view: ' + name)
    return {name: views[name] for name in ['decor', 'android:id/content', 'app:id/stack_root',
                                         'app:id/home_bottom_container', 'app:id/home_bottom_left_container']}


def runtime(path, ratio):
    pattern = re.compile(r'height=(\d+) ratioTenths=' + str(ratio) + r' baseBottom=(\d+) bottom=(\d+)')
    observations = [tuple(map(int, m.groups())) for m in pattern.finditer(path.read_text()) if int(m[1]) > 0]
    if not observations:
        raise ValueError('No measured attach() observation for ratio ' + str(ratio))
    for height, base, bottom in observations:
        if bottom != base + (height * ratio + 500) // 1000:
            raise ValueError('Runtime padding formula / nonaccumulation failed')
    return [{'height': h, 'baseBottom': b, 'bottom': p} for h, b, p in observations]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zero', type=Path, required=True)
    parser.add_argument('--ten', type=Path, required=True)
    parser.add_argument('--zero-log', type=Path, required=True)
    parser.add_argument('--ten-log', type=Path, required=True)
    parser.add_argument('--ten-resumed', type=Path)
    parser.add_argument('--zero-image', type=Path)
    parser.add_argument('--ten-image', type=Path)
    parser.add_argument('--json', type=Path, required=True)
    args = parser.parse_args()
    zero, ten = geometry(args.zero), geometry(args.ten)
    zero_log, ten_log = runtime(args.zero_log, 0), runtime(args.ten_log, 100)
    if zero['decor'] != ten['decor'] or zero['android:id/content'] != ten['android:id/content']:
        raise ValueError('Window/content container geometry must match')
    height = ten['decor'][3] - ten['decor'][1]
    expected = (height * 100 + 500) // 1000
    if ten_log[-1]['bottom'] - ten_log[-1]['baseBottom'] != expected:
        raise ValueError('Runtime measured decor height must match view tree')
    deltas = {}
    for name in ['app:id/stack_root', 'app:id/home_bottom_container', 'app:id/home_bottom_left_container']:
        bottom_delta = zero[name][3] - ten[name][3]
        if bottom_delta != expected:
            raise ValueError('Expected bottom avoidance for ' + name + ': ' + str(bottom_delta))
        deltas[name] = bottom_delta
    if args.ten_resumed and geometry(args.ten_resumed) != ten:
        raise ValueError('Foreground resume changed / accumulated padding')
    for image in [args.zero_image, args.ten_image]:
        if image:
            data = image.read_bytes()[:24]
            if data[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack('>II', data[16:24]) != (1080, 2400):
                raise ValueError('Unexpected full-window screenshot: ' + str(image))
    result = {'verified': True, 'activity': 'com.baidu.baidumaps.MapsActivity',
              'decorHeightPx': height, 'ratioTenths': [0, 100], 'expectedAvoidancePx': expected,
              'zeroGeometry': zero, 'tenGeometry': ten, 'bottomDeltasPx': deltas,
              'zeroRuntime': zero_log, 'tenRuntime': ten_log,
              'resumeStable': args.ten_resumed is not None,
              'screenshots': [str(p.resolve()) for p in [args.zero_image, args.ten_image] if p]}
    args.json.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n')
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
