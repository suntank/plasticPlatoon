"""Reusable collision queries for compiled Quake II maps."""
import math
from verify_sandkeep import PLAYER_MASK, PLAYER_MAXS, PLAYER_MINS, SOLID


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def mul(a, scale):
    return tuple(x * scale for x in a)


class Collision:
    """Compiled brush queries with a BSP broad phase and all doors opened."""
    def __init__(self, bsp):
        self.bsp = bsp
        self.models = []
        for entity, model, offset in bsp.bmodels:
            if entity['keys'].get('classname') == 'func_door':
                offset = bsp.open_door_offset(entity, model, offset)
            self.models.append((entity, model, offset))

    def candidates(self, point, mins, maxs):
        center = tuple(point[i] + (mins[i] + maxs[i])/2 for i in range(3))
        extents = tuple((maxs[i] - mins[i])/2 for i in range(3))
        nodes, brushes = [self.bsp.models[0][9]], set()
        while nodes:
            node = nodes.pop()
            if node < 0:
                leaf = self.bsp.leaves[-node-1]
                first, count = leaf[-2:]
                brushes.update(self.bsp.leafbrushes[first:first+count])
                continue
            plane, front, back = self.bsp.nodes[node]
            n = self.bsp.planes[plane]
            distance = sum(n[i] * center[i] for i in range(3)) - n[3]
            radius = sum(abs(n[i]) * extents[i] for i in range(3)) + .001
            if distance + radius >= 0:
                nodes.append(front)
            if distance - radius <= 0:
                nodes.append(back)
        return brushes

    def hit(self, point, mins=PLAYER_MINS, maxs=PLAYER_MAXS, models=True):
        if self.bsp.point_contents(point) & SOLID:
            return 'world solid at origin'
        for index in self.candidates(point, mins, maxs):
            if self.bsp.brush_overlaps(index, point, mins, maxs, PLAYER_MASK):
                return f'world brush {index}'
        if models:
            for entity, model, offset in self.models:
                local = sub(point, offset)
                for index in self.bsp.model_brushes[model]:
                    if self.bsp.brush_overlaps(index, local, mins, maxs, PLAYER_MASK):
                        return f"{entity['keys'].get('classname')} model {model} brush {index}"
        return None

    def ray(self, start, end):
        """First world-solid entry; door models are intentionally excluded."""
        low = tuple(min(a, b) for a, b in zip(start, end))
        high = tuple(max(a, b) for a, b in zip(start, end))
        hit = None
        for index in self.candidates((0, 0, 0), low, high):
            first, count, contents = self.bsp.brushes[index]
            if not contents & SOLID:
                continue
            enter, leave = 0., 1.
            for side in self.bsp.sides[first:first+count]:
                n = self.bsp.planes[side[0]]
                a = sum(n[i] * start[i] for i in range(3)) - n[3]
                b = sum(n[i] * end[i] for i in range(3)) - n[3]
                if a > 0 and b > 0:
                    enter = 2.
                    break
                if a > b:
                    enter = max(enter, a / (a-b))
                elif b > a:
                    leave = min(leave, a / (a-b))
                if enter > leave:
                    break
            if enter <= leave and enter <= 1 and (hit is None or enter < hit['fraction']):
                hit = {'fraction': enter, 'brush': index,
                       'point': add(start, mul(sub(end, start), enter))}
        return hit

    def standing(self, floor):
        nominal = add(floor, (0, 0, 24.1))
        blocker = self.hit(nominal)
        if not blocker:
            return nominal, 0, None
        for rise in range(1, 19):
            point = add(nominal, (0, 0, rise))
            if not self.hit(point):
                return point, rise, blocker
        return None, None, blocker

    def walk(self, floors):
        previous, samples, rises = None, 0, 0
        for start, end in zip(floors, floors[1:]):
            count = max(1, math.ceil(math.dist(start, end) / 6))
            for t in range(count + 1):
                floor = add(start, mul(sub(end, start), t/count))
                point, rise, blocker = self.standing(floor)
                samples += 1
                if point is None:
                    return {'clear': False, 'samples': samples, 'floor': floor, 'blocker': blocker}
                if previous is not None and point[2] - previous[2] > 18.03125:
                    return {'clear': False, 'samples': samples, 'floor': floor,
                            'blocker': 'rise exceeds the engine step height'}
                previous = point
                rises += bool(rise)
        return {'clear': True, 'samples': samples, 'raised_samples': rises}
