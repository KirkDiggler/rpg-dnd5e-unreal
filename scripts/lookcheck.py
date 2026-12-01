#!/usr/bin/env python3
"""Check projected scene subjects against their screenshot footprints."""
from collections import deque
from pathlib import Path
import re
import sys
from PIL import Image


PIXEL = re.compile(r'\bPIXEL (\S+) (-?\d+) (-?\d+) (-?\d+) (-?\d+) (NATIVE|SHADOW|#[0-9A-Fa-f]{6})\b')
COLOUR = re.compile(r'\bCOLOUR (\S+) #[0-9A-Fa-f]{6}\b')
FIGURE = re.compile(r'\bFIGURE (\S+) (native=\S+|downed=shape|shape)\b')
LOST = re.compile(r'\bLOST (\S+)')


def pixels(image, rect):
    x0, y0, x1, y1 = rect
    if 0 <= x0 <= x1 < image.width and 0 <= y0 <= y1 < image.height:
        data = image.load()
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                yield data[x, y]


def near(pixel, target):
    return all(abs(value - ref) <= 16 for value, ref in zip(pixel, target))


def read_shot(frame, filename):
    subjects, members, buttons = {}, {}, {}
    level = None
    settled = None
    bar = events = None
    described, shown = deque(maxlen=8), deque(maxlen=8)
    waited = False
    with open(filename, encoding='utf-8', errors='replace') as log:
        for line in log:
            if match := re.search(r'LogRpgPlay: Display: SHOT (.+)\s*$', line.rstrip()):
                if Path(match[1]).name == Path(frame).name:
                    return subjects, members, buttons, level, settled, bar, events, described, shown, waited
                subjects.clear()
                buttons.clear()
                bar = events = None
            elif match := re.search(r'\bCAM level ([A-D])', line):
                level, settled = match[1], None
            elif match := re.search(r'\bCAM settle ([A-D])', line):
                settled = match[1]
            elif match := re.search(r'LogRpgPlay: Display: EVENTS act id=\S+ (.+)$', line.rstrip()):
                described.append(match[1])
                waited = waited or match[1] == 'alice waits'
            elif 'LogRpgPlay: Display: PANEL scale=' in line:
                shown.clear()
            elif match := re.search(r'LogRpgPlay: Display: EVENTS show (.+)$', line.rstrip()):
                shown.append(match[1])
            elif 'LogRpgPlay: Display: EVENTS restarted' in line:
                described.clear()
                shown.clear()
                waited = False
            elif match := re.search(r'\bPANEL bar ((?:-?\d+ ?){4})$', line.rstrip()):
                bar = tuple(map(int, match[1].split()))
            elif match := re.search(r'\bPANEL events ((?:-?\d+ ?){4}) lines=(\d+)$', line.rstrip()):
                events = tuple(map(int, match[1].split())), int(match[2])
                shown.clear()  # this rectangle is followed by its newest-first cue identities
            elif match := re.search(r'\bPANEL (.+) (-?\d+) (-?\d+) (-?\d+) (-?\d+) enabled=([01])', line):
                name, *coords, enabled = match.groups()
                buttons[name] = tuple(map(int, coords)), enabled == '1'
            elif match := PIXEL.search(line):
                name, *coords, colour = match.groups()
                subjects[name] = tuple(map(int, coords)), colour
            elif match := COLOUR.search(line):
                members[match[1]] = False
            elif match := FIGURE.search(line):
                members[match[1]] = match[2].startswith('native=')
            elif match := LOST.search(line):
                members.pop(match[1], None)
    return {}, {}, {}, None, None, None, None, (), (), False


def in_frame(image, rect):
    x0, y0, x1, y1 = rect
    return 0 <= x0 < x1 < image.width and 0 <= y0 < y1 < image.height


def bottom_third(image, rect):
    return rect is not None and in_frame(image, rect) and rect[1] >= image.height * 2 / 3


def special(image, subjects, buttons, level, settled, bar, events, described, shown, waited, args):
    mode, name, *rest = args
    row = subjects.get('alice' if mode == 'camera' else name)
    floor = ((0x9E, 0xA3, 0xA8), (0xC9, 0xA6, 0x6B), (0x2D, 0x31, 0x38))
    if mode in ('camera', 'shadow') and row:
        rect, colour = row
        if colour.startswith('#'):
            target = tuple(int(colour[i:i + 2], 16) for i in (1, 3, 5))
            count = sum(near(pixel, target) for pixel in pixels(image, rect))
        else:
            count = sum(not any(near(pixel, tone) for tone in floor) for pixel in pixels(image, rect))
        if mode == 'camera':
            x0, y0, x1, y1 = rect
            return (level == settled == name and count >= 20
                    and (colour == 'NATIVE' if rest == ['1'] else colour.startswith('#'))
                    and abs((x0 + x1) / 2 - image.width / 2) <= 0.2 * image.width
                    and abs((y0 + y1) / 2 - image.height / 2) <= 0.2 * image.height)
        return colour == 'SHADOW' and count >= 20
    if mode == 'panel' and name in buttons:
        rect, enabled = buttons[name]
        return (enabled and bottom_third(image, bar) and bottom_third(image, rect)
                and sum(near(pixel, (0x25, 0x74, 0xAD)) for pixel in pixels(image, rect)) >= 20)
    if mode == 'events' and events and bar:
        rect, lines = events
        if not (0 <= lines <= 3 and lines == len(shown) and in_frame(image, rect) and rect[3] <= bar[1]):
            return False
        # The log binds text to the widget; bright pixels in its rect prove
        # the UI was actually rendered into this frame, not just reported.
        has_text = sum(min(pixel) >= 150 for pixel in pixels(image, rect)) >= 20
        if name == 'opening':
            return has_text
        if name == 'walk':
            return has_text and bool(shown) and shown[0] == 'alice walks'
        if name == 'after-wait':
            return has_text and waited and 'alice waits' in shown
    return False


def main():
    if len(sys.argv) < 3:
        print('usage: lookcheck.py <frame.png> <run-log> [camera LEVEL MOUNTED|shadow MEMBER|panel LABEL|events opening|walk|after-wait]', file=sys.stderr)
        return 1
    subjects, members, *evidence = read_shot(*sys.argv[1:3])
    if len(sys.argv) > 3:
        try:
            with Image.open(sys.argv[1]) as frame:
                ok = special(frame.convert('RGB'), subjects, *evidence, sys.argv[3:])
        except OSError:
            ok = False
        print(f'{"PASS" if ok else "FAIL"} {sys.argv[3]} {sys.argv[4]}')
        return int(not ok)
    failed = False
    for member, native in sorted(members.items()):
        if member not in subjects or (subjects[member][1] == 'NATIVE') != native:
            print(f'FAIL palette {member}: no PIXEL')
            failed = True
    if not subjects:
        print('FAIL palette no-subjects: 0')
        return 1
    with Image.open(sys.argv[1]) as frame:
        image = frame.convert('RGB')
        floor = set()
        for name, (rect, colour) in subjects.items():
            if name == 'start' or name.startswith('cell-'):
                target = tuple(int(colour[i:i + 2], 16) for i in (1, 3, 5))
                floor.update(pixel for pixel in pixels(image, rect) if near(pixel, target))
        for name, (rect, colour) in subjects.items():
            if name == 'start':
                continue
            if colour in ('NATIVE', 'SHADOW'):
                count = sum(not any(near(pixel, tone) for tone in floor) for pixel in pixels(image, rect)) if floor else 0
            else:
                target = tuple(int(colour[i:i + 2], 16) for i in (1, 3, 5))
                count = sum(near(pixel, target) for pixel in pixels(image, rect))
            print(f'palette {name} {colour}: {count}')
            if count < 20:
                print(f'FAIL palette {name} {colour}: {count}')
                failed = True
    if not failed:
        print('PASS palette')
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())
