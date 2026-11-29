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


def warm_pixels(image, rect):
    return sum(r >= 58 and r - b >= 24 and g >= b for r, g, b in pixels(image, rect))


def hud_assets(frame, filename):
    slots = set()
    offered = {}
    border = None
    with open(filename, encoding='utf-8', errors='replace') as log:
        for line in log:
            if (shot := re.search(r'LogRpgPlay: Display: SHOT (.+)$', line.rstrip())) and Path(shot[1]).name == Path(frame).name:
                return slots, offered, border
            if slot := re.search(r'\bHUD skin (border|button) (/Game/\S+)', line):
                slots.add(slot[1])
            if 'LogRpgPlay: Display: AFFORD clock=' in line:
                offered.clear()
            if verb := re.search(r'\bAFFORD activate (.+) enabled=([01])', line):
                offered[verb[1]] = verb[2] == '1'
            if rect := re.search(r'\bPANEL skin-border ((?:-?\d+ ?){4}) box=1$', line.rstrip()):
                border = tuple(map(int, rect[1].split()))
    return set(), {}, None


def special(image, subjects, buttons, level, settled, bar, events, described, shown, waited, args, hud):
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
    skin, offered, border = hud
    if mode == 'activate':
        return bool(offered) and any(offered.values()) and all(
            label in buttons and buttons[label][1] == enabled and bottom_third(image, buttons[label][0])
            for label, enabled in offered.items()) and all(
            special(image, subjects, buttons, level, settled, bar, events, described, shown, waited,
                    ['panel', label], hud) for label, enabled in offered.items() if enabled)
    if mode == 'skin':
        return (skin == {'border', 'button'} and name in buttons and border is not None and border == bar
                and events is not None and events[0][3] <= border[1] and in_frame(image, border)
                and warm_pixels(image, border) >= 20 and warm_pixels(image, buttons[name][0]) >= 20)
    if mode == 'panel' and name in buttons:
        rect, enabled = buttons[name]
        return (enabled and bottom_third(image, bar) and bottom_third(image, rect)
                and (warm_pixels(image, rect) >= 20 if 'button' in skin else
                     sum(near(pixel, (0x25, 0x74, 0xAD)) for pixel in pixels(image, rect)) >= 20))
    if mode == 'events' and events and bar:
        rect, lines = events
        if not (2 <= lines <= 8 and in_frame(image, rect) and rect[3] <= bar[1]):
            return False
        # The log binds text to the widget; bright pixels in its rect prove
        # the UI was actually rendered into this frame, not just reported.
        has_text = sum(min(pixel) >= 150 for pixel in pixels(image, rect)) >= 20
        if name == 'opening':
            return has_text
        if name == 'walk':
            return has_text and bool(shown) and shown[-1] == 'alice walks'
        if name == 'after-wait':
            return has_text and waited and lines == 8 and len(shown) == 8 and shown == described
    return False


def pointer_gate(log, action):
    label = {'say': 'Say', 'help': 'Help', 'activate': 'Dodge'}[action]
    events = [row.split('LogRpgPlay: Display: ', 1)[1].strip()
              for row in Path(log).read_text(errors='replace').splitlines() if 'LogRpgPlay: Display: ' in row]
    clicks = []
    for phase in ('down', 'up'):
        pattern = rf'^POINTER {phase} {label} enabled=([01]) x=(\S+) y=(\S+) why=(.*)$'
        matches = [(i, re.match(pattern, row)) for i, row in enumerate(events) if re.match(pattern, row)]
        if len(matches) != 1:
            return False
        clicks.append(matches[0])
    (a, down), (b, up) = clicks
    if a >= b or down.groups()[:3] != up.groups()[:3]:
        return False
    coords = tuple(map(float, down.groups()[1:3]))
    rows = [re.match(rf'^PANEL {label} (\d+) (\d+) (\d+) (\d+) enabled=([01])$', row) for row in events[:a]]
    rect = next((row for row in reversed(rows) if row), None)
    if not rect:
        return False
    l, t, r, h = map(int, rect.groups()[:4])
    if rect[5] != down[1] or abs((l+r)/2 - coords[0]) > 1 or abs((t+h)/2 - coords[1]) > 1:
        return False
    after = events[b+1:]
    if action != 'help':
        wanted = 'ARM say' if action == 'say' else 'VERB activate Dodge '
        hits = [i for i, row in enumerate(events) if row.startswith(wanted)]
        if down[1] != '1' or len(hits) != 1 or hits[0] <= b:
            return False
        return action == 'say' or (any(row.startswith('BEAT activated ') for row in after)
                                    and not any(row.startswith('REFUSED activate ') for row in after))
    boundary = next((i for i, row in enumerate(after) if row.startswith('POINTER down ')), len(after))
    return down[1] == '0' and bool(down[4]) and down[4] == up[4] and not any(
        row.startswith(('ARM ', 'VERB ', 'WORLD pointer ')) for row in events[a+1:b] + after[:boundary])


def main():
    if len(sys.argv) == 4 and sys.argv[1] == 'pointer':
        return int(not pointer_gate(sys.argv[2], sys.argv[3]))
    if len(sys.argv) < 3:
        print('usage: lookcheck.py <frame.png> <run-log> [camera LEVEL MOUNTED|shadow MEMBER|panel LABEL|activate opening|skin LABEL|events opening|walk|after-wait]', file=sys.stderr)
        return 1
    subjects, members, *evidence = read_shot(*sys.argv[1:3])
    if len(sys.argv) > 3:
        try:
            with Image.open(sys.argv[1]) as frame:
                ok = special(frame.convert('RGB'), subjects, *evidence, sys.argv[3:], hud_assets(*sys.argv[1:3]))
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
