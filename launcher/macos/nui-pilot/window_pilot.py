"""Passive pilot: attest the exact native window, then map measured Win32 crop."""
import importlib.util
import json
from pathlib import Path
import subprocess
import time

_spec = importlib.util.spec_from_file_location("nui_frame_geometry", Path(__file__).resolve().with_name("frame_geometry.py"))
_module = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(_module)
content_insets = _module.content_insets

def resolve(config, geometry, *, run=subprocess.run, clock=time.monotonic, sleep=time.sleep):
    if geometry is None or not config:
        return None
    until=clock()+4
    identity=config["probe"]
    args=[identity,"--probe",str(config["group"]),str(config["birth"]),config["wine"]]
    while clock()<until:
        try:
            result=run(args,capture_output=True,check=True,timeout=0.8)
            data=json.loads(result.stdout)
            if not isinstance(data,dict):
                return None
            pid,wid,frame=(data.get("pid"),data.get("windowID"),data.get("frameQuartzPoints"))
            if not(type(pid) is int and pid>1 and type(wid) is int and 0<wid<=2**32-1 and isinstance(frame,list) and len(frame)==4):
                return None
            crop=content_insets(*frame[2:4],geometry)
            if crop is None:
                return None
            return ("--pid",pid,"--window-id",wid,"--content-insets",*crop,"--pin-size",*frame[2:4])
        except (OSError, subprocess.SubprocessError, ValueError):
            sleep(0.12)
    return None
