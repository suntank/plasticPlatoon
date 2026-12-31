"""Shared brush and entity primitives for level and prefab generators."""
CREAM = 'bedroom/trim'
SKY = 'sandkeep/sky'


def point(p):
    return '( '+' '.join(f'{v:g}' for v in p)+' )'


def face(points, texture, *, detail=False, scale=1, shift=(0,0), flags=0, value=0):
    sx,sy = (scale,scale) if isinstance(scale,(int,float)) else scale
    return (' '.join(point(p) for p in points)+f' {texture} {shift[0]:g} {shift[1]:g} 0 '
            f'{sx:g} {sy:g} {134217728 if detail else 0} {flags} {value}\n')


def box(bounds, texture=CREAM, *, detail=False, overrides=None, scale=1):
    x,y,z,X,Y,Z = bounds
    assert x<X and y<Y and z<Z, bounds
    planes = [((x,y,z),(x,Y,Z),(x,y,Z)),((X,y,z),(X,Y,Z),(X,Y,z)),
              ((x,y,z),(X,y,Z),(X,y,z)),((x,Y,z),(X,Y,Z),(x,Y,Z)),
              ((x,y,z),(X,Y,z),(x,Y,z)),((x,y,Z),(X,Y,Z),(X,y,Z))]
    out = []
    for i,plane in enumerate(planes):
        options = dict(texture=texture,detail=detail,scale=scale)
        options.update((overrides or {}).get(i,{}))
        if options['texture']==SKY:
            options['flags']=4
        out.append(face(plane,**options))
    return '{\n'+''.join(out)+'}\n'


def sub(a,b):
    return tuple(x-y for x,y in zip(a,b))


def cross(a,b):
    return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])


def convex(polygons, texture, *, detail=False, top_texture=None):
    points = [p for poly in polygons for p in poly]
    center = [sum(p[i] for p in points)/len(points) for i in range(3)]
    out=[]
    for poly in polygons:
        a,b,c=poly[:3]
        n=cross(sub(a,b),sub(c,b))
        if sum(n[i]*(center[i]-b[i]) for i in range(3))>0:
            a,c=c,a
            n=tuple(-v for v in n)
        out.append(face((a,b,c),top_texture if top_texture and n[2]>0 else texture,detail=detail))
    return '{\n'+''.join(out)+'}\n'


def subtract(bounds, hole):
    low=[max(bounds[i],hole[i]) for i in range(3)]
    high=[min(bounds[i+3],hole[i+3]) for i in range(3)]
    if any(a>=b for a,b in zip(low,high)):
        return [bounds]
    x,y,z,X,Y,Z=bounds
    a,b,c=low;A,B,C=high
    pieces=[(x,y,z,a,Y,Z),(A,y,z,X,Y,Z),(a,y,z,A,b,Z),
            (a,B,z,A,Y,Z),(a,b,z,A,B,c),(a,b,C,A,B,Z)]
    return [p for p in pieces if all(p[i]<p[i+3] for i in range(3))]


def merge_boxes(boxes):
    """Remove construction seams without opening any of the solid partitions."""
    changed=True
    while changed:
        changed=False
        for axis in range(3):
            other=[i for i in range(6) if i not in (axis,axis+3)]
            groups={}
            for b in boxes:
                groups.setdefault(tuple(b[i] for i in other),[]).append(b)
            merged=[]
            for group in groups.values():
                group.sort(key=lambda b:b[axis])
                current=list(group[0])
                for nxt in group[1:]:
                    if current[axis+3]==nxt[axis]:
                        current[axis+3]=nxt[axis+3]
                        changed=True
                    else:
                        merged.append(tuple(current));current=list(nxt)
                merged.append(tuple(current))
            boxes=merged
    return sorted(boxes)


def entity(classname, origin=None, **values):
    keys={'classname':classname}
    if origin is not None:
        keys['origin']=' '.join(f'{v:g}' for v in origin)
    keys.update(values)
    return '{\n'+''.join(f'"{k}" "{v}"\n' for k,v in keys.items())+'}\n'
