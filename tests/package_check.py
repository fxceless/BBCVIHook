"""Exercise the optional archive worker against fixtures only."""
from pathlib import Path
import ctypes as c
import os
import sys
import tempfile
import zipfile
import shutil

source=Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=source.parent) as folder:
    root=Path(folder)
    launcher=root
    root=launcher/'mods/BBCVIHook'
    root.mkdir(parents=True)
    dll=root/source.name
    shutil.copyfile(source,dll)
    (root/'vise.log').write_text('Test\n'+os.environ['USERPROFILE']+'\n')
    (root/'BBCVIHook.ini').write_text('test=abc\npassword=private')
    store=root/'scripts/.data'
    store.mkdir(parents=True)
    (store/'personal.json').write_text('not included')
    lib=c.CDLL(str(dll))
    path=c.create_string_buffer(4096)
    assert lib.supportBundle(path,len(path))
    with zipfile.ZipFile(path.value.decode()) as z:
        assert not z.testzip()
        assert b'%USERPROFILE%' in z.read('vise.log')
        assert b'private' not in z.read('BBCVIHook.ini').replace(b'private setting removed',b'')
        assert b'personal.json' not in z.read('mods.txt')
        assert b'BBCVIHook' in z.read('info.txt')
    import time, struct, json
    info=c.create_string_buffer(4096)
    game=launcher/"game"
    game.mkdir()
    (game/'game_scarlett_master.exe').touch()
    config=launcher/"launcher-config.json"
    config.write_text(json.dumps({"paths":{"gameDir":"../game"}}))
    assert lib.rpfModInfo(info,len(info))>0 and b"game: not configured" in info.value
    config.write_text(json.dumps({"paths":{"gameDir":str(game)}}),encoding="utf-8-sig")
    assert lib.rpfModInfo(info,len(info))>0 and str(game).encode() in info.value
    lib.thumbGet.argtypes=[c.c_char_p,c.c_char_p,c.c_int]
    assert lib.thumbGet(b"invalid",b"00000001",64)==-1 and lib.thumbGetError(None,0)>0
    model=root/'cache/models/vehicle/00000001.glb'
    model.parent.mkdir(parents=True)
    meta=dict(asset=dict(version='2.0'),buffers=[dict(byteLength=36)],bufferViews=[dict(buffer=0,byteLength=36)],
              accessors=[dict(bufferView=0,type="VEC3",componentType=5126,count=3)],
              meshes=[dict(primitives=[dict(attributes=dict(POSITION=0))])],
              nodes=[dict(mesh=0,scale=[2,1,1])],scenes=[dict(nodes=[0])])
    raw=json.dumps(meta).encode()
    raw+=b' '*(-len(raw)%4)
    verts=struct.pack('<9f',0,0,0,1,0,0,0,1,0)
    model.write_bytes(struct.pack('<4s4I',b'glTF',2,len(raw)+64,len(raw),0x4e4f534a)+raw+struct.pack('<II',36,0x004e4942)+verts)
    for _ in range(200):
        tex=lib.thumbGet(b"vehicle",b"00000001",64)
        if tex!=-2:break
        time.sleep(.01)
    assert tex>=0 and lib.thumbGet(b"vehicle",b"00000001",64)==tex
    lib.textureSwapAdd.argtypes=[c.c_char_p,c.c_uint64,c.c_uint32,c.c_uint32,c.c_void_p]
    lib.bbc_texture_read_v1.argtypes=[c.c_char_p,c.c_uint64,c.c_uint32,c.c_void_p,c.c_uint32]
    out=c.create_string_buffer(8)
    name=b"example.ttpf"
    start=2**35+5
    a=lib.textureSwapAdd(name,start,3,8,b"abcdEFGH")
    assert a>0 and not lib.bbc_texture_read_v1(b"wrong.ttpf",start,3,out,8)
    assert not lib.bbc_texture_read_v1(name,start,4,out,8) and lib.textureSwapReads(a)==0
    assert lib.bbc_texture_read_v1(b"a/EXAMPLE.ttpf",start,3,out,8)==a and out.raw==b"abcdEFGH"
    b=lib.textureSwapAdd(None,start,3,8,b"newbytes")
    assert b>a and not lib.bbc_texture_read_v1(None,start,3,out,8)
    assert lib.bbc_texture_read_v1(name,start,3,out,8)==b and out.raw==b"newbytes"
    assert lib.textureSwapRemove(b) and lib.bbc_texture_read_v1(name,start,3,out,8)==a
    assert out.raw==b"abcdEFGH"
    loan=lib.bbc_texture_source_v1
    loan.argtypes=[c.c_char_p,c.c_uint64,c.c_uint32,c.c_uint32]
    loan.restype=c.c_void_p
    address=loan(name,start,3,8)
    assert address and c.string_at(address,8)==b"abcdEFGH"
    assert not loan(name,start,3,9) and loan(name,start,3,8)==address
    assert lib.textureSwapReads(a)==4 and lib.textureSwapRemove(a) and lib.textureSwapReads(a)==-1
    assert not loan(name,start,3,8) and c.string_at(address,8)==b"abcdEFGH"
    assert not lib.bbc_texture_read_v1(name,start,3,out,8)
    assert not lib.textureReplace(b"../outside.ttpf",1,b"invalid.png")
    import _ctypes
    _ctypes.FreeLibrary(lib._handle)
print('Support archive verified')
