"""Absolute 640x480 pixel oracles. No reference screenshot required."""
from pathlib import Path
import sys
import struct
import subprocess
import zlib


def chunk(tag, data):
    return (struct.pack('>I', len(data)) + tag + data
            + struct.pack('>I', zlib.crc32(tag+data)))


folder = Path(sys.argv[1]).resolve()
if not folder.is_relative_to(Path(__file__).resolve().parents[1] / 'build'):
    raise SystemExit('Expected a temporary build directory')
(folder/'white.png').write_bytes(
    b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>2I5B', 2, 2, 8, 6, 0, 0, 0))
    + chunk(b'IDAT', zlib.compress((b'\0'+b'\xff'*8)*2))+chunk(b'IEND', b''))
(folder/'test.dnh').write_text("""#TouhouDanmakufu[Package]
#Title["Geometry"]
@Initialize {
    let path=GetCurrentScriptDirectory() ~ "white.png";
    let p=ObjPrim_Create(OBJ_PRIMITIVE_2D);
    ObjPrim_SetPrimitiveType(p,PRIMITIVE_TRIANGLESTRIP);
    ObjPrim_SetTexture(p,path);
    ObjPrim_SetVertexCount(p,4);
    ascent(i in 0..4) {
        ObjPrim_SetVertexPosition(p,i,(i%2)*40,trunc(i/2)*20,0);
        ObjPrim_SetVertexUV(p,i,0.5,0.5);
        ObjPrim_SetVertexColor(p,i,255,255,255);
        ObjPrim_SetVertexAlpha(p,i,255);
    }
    let s=ObjPrim_Create(OBJ_SPRITE_2D);
    ObjPrim_SetTexture(s,path);
    ObjSprite2D_SetSourceRect(s,0,0,2,2);
    ObjSprite2D_SetDestRect(s,0,0,40,20);
    let a=[p,s];
    ascent(i in 0..2) {
        Obj_SetRenderPriorityI(a[i],30);
        ObjRender_SetScaleXYZ(a[i],2,0.5,1);
        ObjRender_SetAngleZ(a[i],90);
        ObjRender_SetPosition(a[i],100+i*200,20,0);
    }
    ascent(i in 0..2) {
        let t=ObjText_Create();
        Obj_SetRenderPriorityI(t,30);
        ObjText_SetFontType(t,"Segoe UI");
        ObjText_SetFontSize(t,48);
        ObjRender_SetColor(t,128,240,255);
        ObjText_SetText(t,"MMMMMM");
        ObjText_SetMaxWidth(t,400);
        ObjText_SetHorizontalAlignment(t,ALIGNMENT_RIGHT);
        ObjText_SetAutoTransCenter(t,false);
        ObjText_SetTransCenter(t,0,0);
        ObjRender_SetScaleXYZ(t,0.5,0.5,1);
        ObjRender_SetPosition(t,40+360*i,180,0);
        if(i==1){ObjRender_SetAngleZ(t,90);}
    }
}
@MainLoop{yield;}
""",encoding='utf-8-sig')
for backend in ('d3d11','d3d12','vulkan'):
    path=folder/f'geometry-{backend}.bmp'
    path.unlink(missing_ok=True)
    result=subprocess.run([str(folder/'dnc.exe'),'--headless','--warp-render','--backend='+backend,
                           '--frames','5','--dump-frame',path.name],cwd=folder,capture_output=True,timeout=120)
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors='replace'))
    pixels=path.read_bytes()
    assert len(pixels)==54+640*480*3
    groups=[[] for _ in range(4)]
    for y in range(480):
        for x in range(640):
            if pixels[54+((479-y)*640+x)*3]>64:
                groups[(x>=200) if y<140 else 2+(x>=320)].append((x,y))
    boxes=[]
    for group in groups:
        xs,ys=zip(*group)
        boxes.append((min(xs),min(ys),max(xs)+1,max(ys)+1))
    print(backend,boxes)
    for box,left in zip(boxes,(90,290)):
        assert all(abs(a-b)<=2 for a,b in zip(box,(left,20,left+10,100))),box
    # Width = 400 scaled by 1/2. Ink ends near the right alignment anchor.
    for box in [boxes[2],(boxes[3][1]-140,580-boxes[3][2],boxes[3][3]-140,580-boxes[3][0])]:
        l,t,r,b=box
        assert abs(r-240)<=6 and 88<=r-l<=103 and 13<=b-t<=22 and 178<=t<=196,box
