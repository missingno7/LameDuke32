"""Small dependency-free reader for the existing DOS EXEV0001 traces."""
import json
from pathlib import Path
import struct
import sys

WIDTHS = {
    "ps":176*17,"sprite":38*4096,"sector":37*1024,"wall":35*8192,"hittype":20*4096,
    "actorscrptr":4*4096,"script":4*6144,"scriptptr":4,"insptr":4,"parsing_actor":4,"killit_flag":1,
    "animwall":6*256,"numanimwalls":2,"animatesect":2*512,"animateptr":4*512,"animategoal":4*512,
    "animatevel":4*512,"animatecnt":4,"msx":4096,"msy":4096,"tempwallptr":4,"level_tick_state":1,
    "randomseed":4,"libc_rand_state":4,"randomstash":2,"lockclock":4,"totalclock":4,"totalclocklock":4,
    "ud":21,"neartagsprite":2,"neartagsector":2,"neartagwall":2,"neartaghitdist":4,
    "camsprite":2,"numwalls":2,"numsectors":2,"spritepal":4096,"show2dwall":1024,"show2dsprite":512,
    "headspritesect":2050,"headspritestat":2050,"prevspritesect":8192,"prevspritestat":8192,
    "nextspritesect":8192,"nextspritestat":8192,"user_quote":4,"user_quote_time":2,"hudpulse":2,
    "syncbits":68,"syncvel":17,"syncsvel":17,"syncangvel":17,"synctics":1,"screenpeek":2,
    "numplayers":2,"connecthead":2,"myconnectindex":2,"reccnt":4,"recstat":4,
    "music_fn":520,"env_music_fn":130,"typemessage":80,"typemessageleng":1,"current_menu":4,
    "extra":40960,"numextras":2,"vel":4,"svel":4,"angvel":4,"connectpoint2":32,
    "osyncbits":68,"osyncvel":17,"osyncsvel":17,"osyncangvel":17,"playerreadyflag":16,
    "keystatus":256,"labelcnt":4,"warning":1,"error":1,"menu_x":2,"menu_y":2,"menu_zoom":2,
    "menu_drag":2,"menu_mouse":2,"menu_previous_buttons":2,"score_names":396,"high_scores":48,
    "parsing_state":1,"brace_depth":1,"checking_ifelse":1,"cached_cansee":2,"hit_sprite":2,
}
FIELDS = None


def demo_count(demo):
    data = demo.read_bytes()
    if len(data) < 7:
        raise ValueError("DMO is shorter than its header")
    n, = struct.unpack_from("<I", data, 3)
    if not n or len(data) != 7 + 8*n:
        raise ValueError("invalid DMO extent")
    return n


def steps(path, demo):
    cfg = [int(x,16) for x in (path/"observer.cfg").read_text().split()]
    data = demo.read_bytes()
    n = demo_count(demo)
    with (path/"steps.bin").open("rb") as f:
        if f.read(8) != b"EXEV0001":
            raise ValueError("incorrect DOS snapshot format")
        size, = struct.unpack("<I", f.read(4))
        if size != cfg[4]:
            raise ValueError("DOS snapshot object extent does not match observer.cfg")
        state = bytearray(size)
        i = 0
        while header := f.read(24):
            if len(header) != 24:
                raise ValueError("truncated DOS step header")
            index, esi, _esp, ip = struct.unpack_from("<4I", header)
            if index != i or esi != i or i >= n or ip != cfg[6]:
                raise ValueError(f"DOS cursor mismatch at {i}")
            expected = bytes(data[7 + lane*n + i] for lane in range(4))
            bits, = struct.unpack_from("<I", data, 7+4*n+4*i)
            expected += struct.pack("<I", bits & ~0x00180000)
            if header[16:] != expected:
                raise ValueError(f"DOS input mismatch at {i}")
            last = -1
            while True:
                block = f.read(4)
                if len(block) != 4:
                    raise ValueError("truncated DOS page list")
                offset, = struct.unpack("<I", block)
                if offset == 0xffffffff:
                    break
                if offset <= last or offset % 256 or offset >= size:
                    raise ValueError("invalid DOS snapshot page")
                last = offset
                width = min(256, size-offset)
                payload = f.read(width)
                if len(payload) != width:
                    raise ValueError("truncated DOS snapshot page")
                state[offset:offset+width] = payload
            yield i, state
            i += 1


def symbols(reference_work):
    work = reference_work.resolve()
    sym = json.loads((work/"cal"/"original"/"runtime.json").read_text(encoding="utf-8"))
    layout = json.loads((work/"cal"/"original"/"layout.json").read_text(encoding="utf-8"))
    base = int(layout["bases"]["2"])
    recon = next((p for p in (work,*work.parents) if (p/"tools"/"le.py").is_file()),None)
    if recon is None:
        raise ValueError("cannot find reconstruction tools from reference work path")
    sys.dont_write_bytecode = True
    sys.path.insert(0,str(recon/"tools"))
    sys.path.insert(0,str(recon/"tools"/"exe"))
    global FIELDS
    import fields
    FIELDS = fields.FIELDS
    from le import LE
    image = recon/"assets"/"D3D.EXE"
    le = LE(image)
    code_base = int(layout["bases"]["1"])
    rand_off = 0x63721
    body = le.obj(1).data
    if body[rand_off:rand_off+2] != b"\x52\xe8":
        raise ValueError("original rand binding does not match the audited signature")
    if rand_off + 6 + struct.unpack_from("<i",body,rand_off+2)[0] != rand_off-6:
        raise ValueError("original rand accessor target differs from the audited signature")
    if body[rand_off-6] != 0xb8 or body[rand_off-1] != 0xc3:
        raise ValueError("original rand accessor differs from the audited signature")
    offsets = {fix.target_off for fix in le.fixups if fix.obj==1 and fix.obj_off==rand_off-5 and fix.target_obj==2}
    if len(offsets) != 1:
        raise ValueError("cannot uniquely resolve original libc RNG state")
    sym["rand"] = rand_off + code_base
    sym["libc_rand_state"] = base + offsets.pop()
    return sym, base
