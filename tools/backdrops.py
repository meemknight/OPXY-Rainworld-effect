"""Compact scenery for Canopy, behind the shared Chainwell gantries.

The OP-XY moves individual paths and circles. Each silhouette is one closed
outline, with a flat end on fine teeth. No clipping, references or subpaths.
"""
import math
import random


def draw(p):
    """Emit five overlays and yield their moving parts by SVG line number."""
    path, dot, wire, line = p.path, p.dot, p.wire, p.line
    width, height = p.width, p.height

    def box(x,y,w,h,tone):
        path([(x,y),(x+w,y),(x+w,y+h),(x,y+h)],tone)

    def skyline(tone, seed, level):
        rng=random.Random(seed)
        for start in (24,120,216):
            x=start
            shape=[(start,117)]
            for j in range(6):
                h=level-rng.randint(0,21)
                shape.extend([(x,h),(x+3,h),(x+3,h-6),(x+7,h-6),
                              (x+7,h),(x+16,h)])
                x+=16
            shape.append((x,117))
            path(shape,tone)
        for k in range(5):
            x=36+k*58
            path([(x,level),(x,level+3),(x+2,level+3),(x+2,level+1),(x+5,level+1),
                  (x+5,level+3),(x+7,level+3),(x+7,level+1),(x+11,level+1),
                  (x+11,level+3),(x+13,level+3),(x+13,level)],tone+37)

    def rings(x,y,colors):
        # Draw adjoining bands. Stacked solid discs would build up opacity
        # at the centre, leaving a dark ghost of the wheel during a fade.
        for (outer,c),(inner,_) in zip(colors,colors[1:]):
            dot(x,y,(outer+inner)/2,None,c,(outer-inner)*p.scale)
        r,c=colors[-1]
        dot(x,y,r,c)

    def pipe(x,w,c):
        pts=[(x,0),(x+w,0)]
        for y in (10,43,76,109):
            pts.extend([(x+w,y),(x+w+2,y),(x+w+2,y+4),(x+w,y+4)])
        pts.extend([(x+w,117),(x,117)])
        for y in (109,76,43,10):
            pts.extend([(x,y+4),(x-2,y+4),(x-2,y),(x,y)])
        path(pts,c)
        box(x+2,0,1.8,117,c+26)

    def crane(x,y,c,s):
        def draw_local(points,col=c):
            path([(x+s*u,y+v) for u,v in points],col)
        # Truss teeth meet a continuous beam and the cab at their base.
        draw_local([(-24,-1),(82,-1),(82,2),(16,2),(16,5),(8,5),
                    (8,2),(-6,2),(-6,9),(-23,9),(-23,2),(-24,2)])
        top=[(-24,-6),(82,-6),(82,-5)]
        for u in range(77,-23,-10):
            top.extend([(u,-5),(u-4,0),(u-6,0),(u-9,-5)])
        path([(x+s*u,y+v) for u,v in top],c)
        for u in (-23,44,80):line(x+s*4,y-21,x+s*u,y-5,1.1,c)
        draw_local([(0,0),(3,-21),(5,-21),(9,0)])
        h=117-y
        draw_local([(0,0),(2,0),(2,h),(0,h)])
        draw_local([(7,0),(9,0),(9,h),(7,h)])
        # A continuous folded lattice instead of separate crossing strokes.
        turns=[(1 if i%2==0 else 8,v) for i,v in enumerate(range(3,h-1,6))]
        draw_local(turns+[(u,v+2) for u,v in reversed(turns)])
        draw_local([(67,2),(68,2),(68,22),(70,22),(70,2),(71,2),
                    (71,22),(73,22),(70,27),(68,27),(65,22),(67,22)])

    def docks():
        box(0,0,width,height,139)
        rings(195,44,[(33,158),(29,176),(25,213)])
        for x,y,w in [(28,16,88),(177,45,70),(102,58,67)]:box(x,y,w,1.3,154)
        skyline(115,237,85)
        crane(238,51,91,-1)
        crane(82,24,52,1)
        wire(22,9,252,0,35,43,1.2)
        wire(219,0,308,11,37,48,1.5)
        for j in range(6):
            x=20+j*51
            path([(x,97),(x+26,97),(x+26,86),(x+49,86),(x+49,117),(x,117)],75)
        for x in (46,283):
            box(x,54,10,63,63)
            box(x-4,53,18,4,48)

    def outfall():
        anchors={}
        box(0,0,width,height,118)
        for x,w in [(26,17),(67,12),(132,9),(218,13),(269,16),(290,23)]:pipe(x,w,76)
        for i,x in enumerate(p.outlet_x):
            rings(x,50,[(34,72),(32,103),(29,65),(24,38),(19,25)])
            grate=[]
            for u in range(x-14,x+15,5):
                grate.extend([(u,56),(u,38),(u+1.5,38),(u+1.5,56)])
            path(grate+[(x+14,58),(x-14,58)],66)
            path([(x-17,58),(x-7,55),(x+15,56),(x+19,71),(x+25,118),(x-24,118)],152)
            # Local origins match scene::water. Two folds pivot at the lip,
            # eight tapering highlights stretch in flight, then spray and foam.
            start=anchors[f'outlet{i}']=len(p.lines)
            for s in (-1,1):
                shape=[(-16,117),(-12,63),(-11,63),(-13,110),(-8,97),
                       (-6,59),(-5,59),(-6,108),(-2,72),(-1,72),(-1,117)]
                path([(s*u,v-57) for u,v in shape],175 if s==1 else 135)
            for w,tone in [(1,204),(.6,126),(.8,213),(1.2,194),
                           (.7,119),(1,199),(.7,188),(.6,210)]:
                path([(-w*.4,0),(w*.3,.4),(w,3.2),(0,4),(-w,3.6)],tone)
            for r,tone in [(.9,205),(1.2,189),(1.1,197),(.8,214)]:
                dot(0,0,r,tone)
            for tone in (171,164,185):
                path('M-13 0 Q-13 -8 -7 -7 Q-3 -16 4 -9 Q12 -10 13 0 Z',tone)
            if len(p.lines)-start!=17:
                raise ValueError('Outfall animation needs 17 shapes per outlet')
        for i in (0,1):wire(35,0,290,0,23+i*8,43,2)
        pipe(154,14,62)
        for x in (48,278):
            path([(x,0),(x+4,0),(x+4,45),(x+11,45),(x+11,49),
                  (x-6,49),(x-6,45),(x,45)],30)
            box(x-4,49,12,2,204)
        return anchors

    def viaduct():
        box(0,0,width,height,182)
        skyline(150,239,94)
        for i in range(4):
            x=12+79*i
            path(f'M{x} 12 L{x+79} 12 L{x+79} 117 L{x+72} 117 L{x+72} 67 '
                 f'C{x+72} 14 {x+7} 14 {x+7} 67 L{x+7} 117 L{x} 117 Z',86)
            path(f'M{x+5} 80 L{x+5} 63 C{x+5} 10 {x+74} 10 {x+74} 63 L{x+74} 80 '
                 f'L{x+72} 80 L{x+72} 63 C{x+72} 15 {x+7} 15 {x+7} 63 L{x+7} 80 Z',116)
            box(x-3,58,18,4,70)
        for x in range(12,314,24):
            path([(x,4),(x+22,4),(x+22,14),(x+17,14),(x+17,7),(x+14,7),
                  (x+14,14),(x+12,14),(x+12,7),(x+9,7),(x+9,14),(x+7,14),
                  (x+7,7),(x+4,7),(x+4,14),(x,14)],78)
        box(0,13,width,4,49)
        for x in (91,170,249):
            wire(x-71,48,x,34,41,54,1.6)
            wire(x,0,x+28,0,49,49)
        for i in range(2):wire(24,78+i*3,315,57+i*6,39,89)
        for x in (46,275):
            line(x,120,x+7,60,5,45)
            for j in (0,7,18):line(x-4,61+j,x+16,64+j,2,43)

    def thicket():
        box(0,0,width,height,103)
        rings(163,54,[(46,118),(41,140),(37,165),(33,211),(29,85)])
        for x in range(26,320,31):line(x+6,117,x,.2,2,72)
        for x in (51,265):
            path([(x,0),(x+18,0),(x+11,26),(x+14,47),(x+8,78),
                  (x+16,121),(x-3,121),(x+3,64),(x+1,36)],59)
        rng=random.Random(240)
        for k in range(7):
            x=4+k*43
            wire(x,0,x+67,0,rng.randint(19,63),38,2)
        for i in range(21):
            x=rng.randint(34,308)
            h=rng.randint(10,43)
            path([(x-3,0),(x+2,0),(x+1,h-8),(x+5,h-10),(x+5,h-8),(x+1,h-6),
                  (x+.5,h-2),(x+4,h-4),(x+4,h-2),(x+.5,h),(x-1,h),(x-1,h-3),
                  (x-5,h-6),(x-5,h-7),(x-1,h-5)],30)
        for x,h in ((55,55),(69,31),(103,38),(217,44),(258,62),(302,29)):
            # Opposing rows of leaflets meet along the leaning stem.
            branches=[]
            for sign in (-1,1):
                row=[]
                for j in range(5):
                    w=h*(.19-j*.018)
                    xx=x+(1 if x<170 else -1)*h*.035*j
                    yy=117-h*j*.15
                    row.extend([(xx+sign,yy),(xx+sign*w,yy-h*.14),
                                (xx+sign*w,yy-h*.18),(xx+sign,yy-3)])
                branches.extend(row if sign<0 else reversed(row))
            path(branches,48)
        wire(20,0,315,0,38,28,2)

    def dynamo():
        box(0,0,width,height,105)
        for x in (39,53,76,250,276,290):pipe(x,10,81)
        rings(p.fan_x,p.fan_y,[(62,50),(59,82),(55,40),(51,116),(48,74),(45,175)])
        blade=[]
        for j in range(6):
            a=math.pi*j/3
            points=[(9,0),(27,.1),(44,.44),(44,1.08),(34,.83),(21,.65),(9,.65)]
            blade.extend((r*math.cos(a+t),r*math.sin(a+t)) for r,t in points)
            dot(p.fan_x+57*math.cos(a),p.fan_y+57*math.sin(a),1.6,42)
        rotor=len(p.lines)
        path(blade,89)
        rings(p.fan_x,p.fan_y,[(12,138),(10,45),(5,86)])
        for i in range(6):box(235,14+i*14,65,6,141)
        for x in (35,82,215,266):
            wire(x-20,0,x+22,0,rng.randint(20,61),37,2)
            path([(x,0),(x+1.5,0),(x+1.5,26),(x+5,26),(x+5,30),
                  (x-4,30),(x-4,26),(x,26)],32)
            box(x-3,30,7,2,222)
        return {'rotor':rotor}

    rng=random.Random(241)
    for outline in (docks,outfall,viaduct,thicket,dynamo):
        yield outline() or {}
