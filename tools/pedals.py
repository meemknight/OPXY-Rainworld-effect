"""Generate Canopy with six layers of scenery and one shared route graph.

Run from the SDK checkout. All moving elements are OP-XY retained nodes.
All six backgrounds live in the same machine and the same SVG.
"""
import json
import math
import random
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from routes import (chainwell, names, header, width, height, header_height,
                    panel_width, panel_height, scale, fan_x, fan_y, outlet_x)
import backdrops

sys.path.insert(0,str(Path.cwd()))
from tooling.screen import page_header
from tooling.svg_safety import ARTWORK_LIMIT
from tooling.definitions import DISPLAY_LIMITS

lines = []

def n(x):
    return str(round(float(x),1)).removesuffix('.0')

def shade(g):
    return 'none' if g is None else '#'+('%02X'%int(g))*3

def emit(tag,attrs,fill,stroke=None,sw=1,node=None,at=(0,0)):
    bind='' if node is None else f' id="rainworld_node_{node}" transform="matrix(1 0 0 1 {at[0]} {at[1]})"'
    # Bound affine elements keep their authored stroke width on the OP-XY.
    pen='' if stroke is None else f' stroke-width="{n(sw*scale if node is not None else sw)}"'
    lines.append(f'<{tag}{bind} {attrs} fill="{shade(fill)}" stroke="{shade(stroke)}"{pen}/>')

def path(points,fill,stroke=None,sw=1,node=None,at=(0,0)):
    if not isinstance(points,str):
        if len(points)>64: raise ValueError('outline budget')
        points='M'+' L'.join(n(x)+' '+n(y) for x,y in points)+' Z'
    emit('path','d="'+points+'"',fill,stroke,sw,node,at)

def dot(x,y,r,c,stroke=None,sw=1,node=None,at=(0,0)):
    emit('circle',f'cx="{n(x)}" cy="{n(y)}" r="{n(r)}"',c,stroke,sw,node,at)

def rect(x,y,w,h,c,rad=0,stroke=None,sw=1):
    if y<0:
        raise ValueError('Room rectangle crosses into the parameter header')
    emit('rect',f'x="{n(x)}" y="{n(y)}" width="{n(w)}" height="{n(h)}" rx="{n(rad)}"',c,stroke,sw)

def line(x,y,a,b,w,c):
    length=math.hypot(a-x,b-y)
    if length<.45:return
    dx=(b-y)*w/length/2
    dy=(x-a)*w/length/2
    path([(x+dx,y+dy),(a+dx,b+dy),(a-dx,b-dy),(x-dx,y-dy)],c)

def actors():
    """Mirrored silhouettes pivot about the rib cage, including on poles."""
    for side in range(2):
        sign = 1 if not side else -1
        for j in range(4):
            t=[-1.7,-.5,.9,-.3][j]
            a=[1.6,0,-1.7,0][j]
            b=[-1.3,0,1.6,0][j]
            # Crested lizard. Tail, foreleg and hind leg change together.
            shape=[(7,-1.2),(7.5,.5),(6,1.1),(3,1.1),(3+a,2.2),(4.5+a,2.4),
                   (4.5+a,3),(2+a,3),(1.2,1.1),(-2.5,1.1),(-4+b,2.4),(-3+b,2.6),
                   (-3+b,3),(-5.4+b,3),(-5.3+b,2),(-4.3,.6),(-8,.1),(-11,t),
                   (-14,t-.9),(-14,t-1.6),(-10,t-1.3),(-7,-1.5),(-4,-2),
                   (-3.4,-3.3),(-2,-2.2),(-.5,-3.8),(.2,-2.3),(2,-3.3),
                   (2,-1.7),(3,-1.6),(3.3,-2.3),(5.5,-2.1)]
            path([(sign*x,y) for x,y in shape],6,188,.62,12+4*side+j,(640,320))
            # Keep the ear narrow and tapered above the bright silhouette.
            shape=[(5,.3),(4,1.1),(2,1.3),(2+a*.7,2.3),(3+a*.7,2.4),
                   (3+a*.7,3),(1+a*.7,3),(0,1.7),(-1.5,1.8),(-2.5+b,2.4),
                   (-1.6+b,2.6),(-1.6+b,3),(-3.7+b,3),(-3.6+b,2),
                   (-3,.8),(-4,0),(-6,t*.7),(-8,t*.3+.7),(-9,t*.3+.3),
                   (-9,t*.3-.5),(-8,t*.3-.2),(-6,t*.7-.8),(-3.7,-1),
                   (-2.1,-2),(.4,-2.1),(.9,-3.7),(1.6,-4.1),(2.4,-3.2),(2.3,-2),(4.6,-.4)]
            path([(sign*x,y) for x,y in shape],254,7,.82,20+4*side+j,(640,320))
        dot(sign*5,-.7,.87,255,None,1,28+side,(640,320))
    for j in range(3):
        path([(-1.8,-.7),(1.8,-.7),(1.8,.7),(-1.8,.7)],255,None,1,30+j,(640,320))

# All still artwork uses room-local coordinates. Paint the distant
# layers with low contrast, reserving pure black for the cutaway walls.
def wire(x,y,xx,yy,sag,c,w=1):
    a=n((x+xx)/2)
    b=(y+yy)/2+sag
    path(f'M{x} {y} Q{a} {n(b)} {xx} {yy} L{xx} {n(yy+w)} Q{a} {n(b+w)} {x} {n(y+w)} Z',c)

def chain(x,y,xx,yy,sag,c,count):
    wire(x,y,xx,yy,sag,c,1.1)
    for i in range(1,count):
        t=i/count
        px=x+(xx-x)*t
        py=y+(yy-y)*t+2*sag*t*(1-t)+.55
        if i%2: dot(px,py,1.6,None,c,.88)
        else: line(px-.4,py-1.6,px+.4,py+1.6,1,c)

def shaft(x,y,w,bottom,c):
    """Vertical pressure pipe with retaining bands."""
    rect(x,y,w,bottom-y,c)
    rect(x+w*.16,y,w*.18,bottom-y,c+25)
    rect(x+w*.72,y,w*.28,bottom-y,c-18)
    for yy in range(y+10,bottom-5,33):
        rect(x-1.8,yy,w+3.6,4,c-15)
        rect(x-1,yy,w+2,1,c+30)

def mill(rng,tone,horizon):
    """Stepped silhouette of service blocks and ventilation stacks in haze."""
    x=7
    while x<width-14:
        w=min(width-x,rng.randint(9,24))
        y=horizon-rng.randint(1,20)
        rect(x,y,w,124-y,tone)
        if w>=13:
            rect(x+2,y-rng.randint(4,13),4,14,tone)
            rect(x+8,y-3,4,4,tone)
            for i in range(3):
                rect(x+2+3*i,y+4,1.4,3,tone+36)
        x+=w

def cables(x,xx,y,count,rng,c):
    for i in range(count):
        u=rng.randint(x,xx)
        h=rng.randint(3,24)
        path([(u-1,y),(u+1.4,y),(u+.6,y+h),(u-.35,y+h)],c)
        if i%3==0 and h>=5:rect(u-1,y+h-5,3,2.5,c)

def well(rng):
    # A deep light shaft bound by two service towers and a heavy chain.
    rect(0,0,width,height,161)
    for x,w,c in [(28,39,119),(273,41,115),(65,4,134),(268,6,137)]:
        rect(x,0,w,124,c)
    for x in (34,48,285,302):
        shaft(x,0,10,117,91)
    for x in (72,255):
        rect(x,47,10,72,147)
        rect(x-4,49,19,2,145)
    mill(rng,133,98)
    for i in range(3):
        y=82+i*6
        wire(40,y,295,y-15,14,100,1.3)
    for x in range(57,300,19):
        rect(x,83,2,39,108)
    rect(56,85,247,2,112)
    wire(43,10,309,2,91,100,1.8)
    chain(54,0,301,0,50,53,45)
    wire(90,0,294,0,26,38,1.7)
    wire(44,0,160,0,37,35)
    chain(24,22,122,0,25,34,19)
    cables(24,72,0,14,rng,43)
    cables(274,316,0,13,rng,42)
    for x in (25,286):
        for y in (46,89):
            rect(x,y,30,3,47)
            line(x+22,y+3,x+11,y+13,2,51)

def wall(rng,side,room):
    """Cutaway side walls surrounding the three levels."""
    lines.append(f'<g transform="matrix({-1 if side else 1} 0 0 1 {width if side else 0} 0)">')
    rect(0,0,17,129,7)
    for y in range(0,121,11):
        w=rng.randint(18,30)
        rect(4,y,w-4,9,24)
        rect(0,y,rng.randint(10,17),11,9)
        rect(w-4,y+1,4,1.6,45)
    shaft(20,0,7,117,43)
    rect(17,0,3,122,12)
    y=room.middle
    rect(12,y-4,26,13,10)
    path([(33,y),(41,y),(27,y+17),(12,y+17),(12,y+10)],9)
    for x in range(20,32,4):rect(x,y,1.5,4,58)
    lines.append('</g>')

def grilles(side,room):
    """Keep the lower grilles clear of the reeds on every bank height."""
    lines.append(f'<g transform="matrix({-1 if side else 1} 0 0 1 {width if side else 0} 0)">')
    for deck in (room.upper,room.lower):
        yy=deck-3
        rect(6,yy-9,24,16,6)
        rect(9,yy-1,12,2,76)
        rect(8,yy-8,2,9,76)
        rect(14,yy-6,11,12,48,1)
        rect(15,yy-5,10,10,5)
        for j in (-3,0,3):rect(17,yy+j-.7,4.5,1.5,167)
        rect(23,yy-6,2,12,104)
        rect(25,deck,11,4,8)
    lines.append('</g>')

def deck(rng,x,xx,y,thick):
    """Dark metal and hanging debris below a thin, uninterrupted landing edge."""
    rect(x,y,xx-x,thick,9)
    rect(x,y,xx-x,.65,52)
    for _ in range((xx-x)//5):
        u=rng.randrange(x+1,xx-2)
        h=rng.choice((2,2,3,4,6))
        path([(u-1,y+1),(u+1.5,y+1),(u+.75,y+h),(u,y+h)],16)
    for u in (x,xx-3):
        rect(u,y-1,3,thick+2,6)
        rect(u+.7,y,1.6,1,118)

def gantries(rng,room):
    for side in (0,1):wall(rng,side,room)
    t,m,l=room.upper,room.middle,room.lower
    for x,y,yy in ((room.a,t,m),(room.b,m,l),(room.c,t,m),(room.d,t,l)):
        rect(x-1,y-6,2,yy-y+10,7)
        rect(x-1,y-5,.55,yy-y+8,74)
        for h in (y-7,y+1,yy+1):
            rect(x-2,h,4,2,12)
    for y,(a,b),start,size in ((t,room.high_gap,25,2),(m,room.mid_gap,26,2),
                                (l,room.low_gap,25,4)):
        deck(rng,start,a,y,size)
        deck(rng,b,width-start,y,size)
    # Broken supports, moss and reflections along the waterline.
    for x in (31,room.low_gap[0]-15,room.low_gap[1]+4,297):
        rect(x,l+3,10,125-l,19)
        line(x+8,l+14,x+17,l+3,2,18)
        rect(x+1,l+6,2,10,58)
    rect(0,117,width,12,32)
    for i in range(34):
        rect(rng.randrange(24,width-45),rng.randrange(118,127),rng.randint(2,17),1,
             rng.choice((51,77,104)))
    for flip in (0,1):
        lines.append(f'<g transform="matrix({-1 if flip else 1} 0 0 1 {width if flip else 0} 0)">')
        path([(0,87),(18,87),(18,l+2),(32,l+2),(36,113),(54,114),(64,121),
              (85,123),(94,129),(0,129)],7)
        for j in range(18):
            x=rng.randint(29,78)
            y=112+(x-28)//4
            h=rng.randrange(4,17)
            s=rng.randint(-6,7)
            path([(x-2,y),(x+s,y-h),(x+s+1,y-h),(x+1,y)],12)
        lines.append('</g>')
        grilles(flip,room)

def scenery():
    """Bind the five movable layers by room number, then reverse their paint order."""
    offsets=[33,33]  # 8 header bars, 4 water details, 18 poses/eyes and 3 vent lights.
    start=len(lines)
    layers=[]
    paints=[]
    anchors={}
    for parts in backdrops.draw(sys.modules[__name__]):
        for name,position in parts.items():
            anchors[name]=offsets[-1]+position-start
        layer=[]
        for leaf in lines[start:]:
            element=ET.fromstring(leaf)
            fill,stroke=element.get('fill'),element.get('stroke')
            if element.tag not in ('path','circle') or (fill=='none')==(stroke=='none'):
                raise ValueError(f'Expected a single explicit backdrop paint: {leaf}')
            tone=stroke if fill=='none' else fill
            gray=int(tone[1:3],16)
            if tone!=shade(gray):
                raise ValueError('The backdrop table stores grayscale only')
            node=offsets[0]+len(paints)
            paints.append((gray,fill=='none'))
            layer.append(leaf.replace(' ',f' id="rainworld_node_{node}" transform="matrix(1 0 0 1 640 320)" ',1))
        del lines[start:]
        layers.append(layer)
        offsets.append(offsets[0]+len(paints))
    # Chainwell is always underneath. Paint Dynamo first and Drydock last
    # so the next room normally sits behind the outgoing room.
    for layer in reversed(layers):
        lines.extend(layer)
    return offsets,anchors,paints

def world():
    rng=random.Random(236)
    # The settings remain outside this group. Platforms, sprites, rotor and
    # scenery share one projection, including the native node transforms.
    lines.append(f'<g transform="matrix({scale} 0 0 {scale} 0 {header_height})">')
    well(rng)
    offsets,anchors,paints=scenery()
    for i in range(32):
        h=4+(i*3)%7
        w=.75 if i%2 else 1
        path([(0,0),(w,0),(w-h*.22,h),(-h*.22,h)],175 if i%2 else 211,
             None,1,offsets[-1]+i,(640,320))
    gantries(rng,chainwell)
    for i in range(2):
        path([(-4,0),(0,-.6),(4,0),(3,1),(-3,1)],161,None,1,8+i,(640,320))
    for i in range(2):
        path([(0,0),(11,0),(9,1.2),(0,1.2)],161,None,1,10+i,(640,320))
    actors()
    lines.append('</g>')
    return offsets,anchors,paints

def build(target,index=0):
    """Regenerate the panel and native layout after validating both SDK budgets."""
    if index not in range(len(names)):
        raise ValueError('Expected an initial background from 0 to 5')
    lines.clear()
    lines.extend(['<g id="rainworld_panel">',
                  page_header('rainworld',0).strip().replace('fill="#000000"/>','fill="#000000" stroke="none"/>',1),
                  '<!-- Canopy. Full-width room below both parameter rows. -->'])
    offsets,anchors,paints=world()
    if len(offsets)!=len(names)+1 or not offsets[-2]<=anchors['rotor']<offsets[-1]:
        raise ValueError('Expected six backgrounds with a rotor in the final room')
    for i in range(len(outlet_x)):
        if not offsets[2]<=anchors[f'outlet{i}']<offsets[3]:
            raise ValueError('Expected both sewer outlets in Outfall')
    lines.append('</g>')
    image=('\n'.join(lines)+'\n').encode()
    node_count=offsets[-1]+32
    print(f'Artwork {len(image)}/{ARTWORK_LIMIT} bytes, {node_count} nodes, layers {offsets}')
    if len(image)>ARTWORK_LIMIT or node_count>DISPLAY_LIMITS['nodes'][1]:
        raise ValueError('Artwork or display binding budget exceeded')
    table=header(index,offsets,anchors,paints)
    config=target/'definition.json'
    data=json.loads(config.read_text(encoding='utf-8'))
    if data['resources']['display']['nodes']!=node_count:
        data['resources']['display']['nodes']=node_count
        config.write_bytes((json.dumps(data,indent=2)+'\n').encode())
    (target/'panel.svg.fragment').write_bytes(image)
    (target/'layout.h').write_bytes(table.encode())

if __name__=='__main__':
    build(Path(sys.argv[1]),int(sys.argv[2]) if len(sys.argv)>2 else 0)
