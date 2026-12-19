"""Developer-only pilot. Never installs or edits Wine. See README."""
import argparse, json, os, pathlib, shutil, signal, socket, subprocess, sys, tempfile, threading, time
import importlib.util
_spec = importlib.util.spec_from_file_location("nui_bundled_broker", pathlib.Path(__file__).resolve().with_name("broker.py"))
_broker = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(_broker)
Session = _broker.Session
P = pathlib.Path
def stop_group(proc):
    # This helper starts a fresh group and owns all its children, including the renderer.
    if proc is None: return
    try: os.killpg(proc.pid,signal.SIGTERM)
    except ProcessLookupError: return
    try: proc.wait(timeout=1)
    except subprocess.TimeoutExpired: pass
    try: os.killpg(proc.pid,signal.SIGKILL)
    except ProcessLookupError: pass
    proc.wait()
def child_port(fd, sock):
    from types import SimpleNamespace
    cfg=json.loads(sys.stdin.buffer.readline(8192))
    # The parent is the owner. Closing its keepalive fd ends the broker and any rendering helper.
    def watch():
        if not os.read(fd,1): os.killpg(os.getpid(),signal.SIGTERM)
    threading.Thread(target=watch,daemon=True).start()
    session=Session.__new__(Session)
    session.listener=socket.socket(fileno=sock);session.listener.settimeout(600)
    session.token=cfg['secret']
    session.serve(cfg['directory'],cfg['host'],bounds=cfg['bounds'])
    return 0
def supervise(env,args,mods,dispatcher,host,host_prefix,bounds):
    # env is the sanitized Process.environment prepared by MacPlay.make, not a saved profile.
    # Browser fixture is selected only by explicit host_prefix and cannot be sent by the game.
    game=None; broker=None; childfd=None; keep=None; listener=None; staged=None
    def interrupt(signum,frame):
        raise KeyboardInterrupt
    previous={sig: signal.signal(sig,interrupt) for sig in (signal.SIGTERM,signal.SIGINT)}
    try:
        with tempfile.TemporaryDirectory(prefix='vimp-nui.',dir='/tmp') as directory:
            try:
                mods=P(mods); dispatcher=P(dispatcher); host=P(host)
                if not (mods.is_dir() and not mods.is_symlink() and mods.stat().st_uid==os.getuid()
                        and not (mods.stat().st_mode & 0o077) and (mods/'vimp.exe').is_file()
                        and not (mods/'vimp.exe').is_symlink() and dispatcher.is_file() and not dispatcher.is_symlink()
                        and host.is_file() and not host.is_symlink() and os.access(host,os.X_OK)):
                    raise ValueError('pilot components missing or session permissions are unsafe')
                target=mods/'vimp-nui-dispatch.exe'
                with dispatcher.open('rb') as src, target.open('xb') as dst:
                    staged=target;shutil.copyfileobj(src,dst)
                session=Session();listener=session.listener
                childfd,keep=os.pipe()
                broker=subprocess.Popen([sys.executable,'-I','-B',str(P(__file__).resolve()),'--broker',
                    str(childfd),str(listener.fileno())],stdin=subprocess.PIPE,
                    stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                    pass_fds=(childfd,listener.fileno()),start_new_session=True)
                os.close(childfd);childfd=None
                broker.stdin.write((json.dumps(dict(directory=directory,host=host_prefix+[str(host)],
                    bounds=bounds,secret=session.token))+'\n').encode());broker.stdin.close()
                trial={**env,**session.environment(),'VIMP_NUI_HOST':'Z:'+str(target.resolve()).replace('/','\\')}
                listener.close();listener=None
            except (OSError,ValueError,RuntimeError):
                if broker is not None: stop_group(broker);broker=None
                trial=env.copy()
                print('NUI pilot not available; launching with original settings.',file=sys.stderr)
            game=subprocess.Popen(args,env=trial,start_new_session=True)
            return game.wait()
    except KeyboardInterrupt:
        return 130
    finally:
        if childfd is not None: os.close(childfd)
        if keep is not None: os.close(keep)
        if broker is not None: stop_group(broker)
        if game is not None and game.poll() is None: stop_group(game)
        if listener is not None: listener.close()
        if staged is not None: staged.unlink(missing_ok=True)
        for sig,old in previous.items(): signal.signal(sig,old)
def main():
    if sys.argv[1:2]==['--broker']:return child_port(int(sys.argv[2]),int(sys.argv[3]))
    p=argparse.ArgumentParser()
    p.add_argument('--mods',required=True);p.add_argument('--dispatcher',required=True);p.add_argument('--host',required=True)
    p.add_argument('--bounds',nargs=4,required=True,type=int);p.add_argument('--hidden-fixture',action='store_true')
    p.add_argument('command',nargs=argparse.REMAINDER);a=p.parse_args()
    if len(a.command)<2 or a.command[0]!='--' or not P(a.command[1]).is_absolute():
        p.error('expected -- /absolute/path [original args ...]')
    if not a.hidden_fixture:
        p.error('live overlay must have a verified game-window target; this pilot only accepts hidden fixtures')
    return supervise(os.environ.copy(),a.command[1:],a.mods,a.dispatcher,a.host,
                     ['/usr/bin/env','VIMP_NUI_OFFLINE_FIXTURE=1'],a.bounds)
if __name__=='__main__':raise SystemExit(main())
