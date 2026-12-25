#!/usr/bin/env python3
# Usage: python3 browser-test.py     on the tablet; an invisible Firefox lists the cameras, shows each one twice and prints the frame rates
import http.server, os, shutil, subprocess, tempfile, threading
PAGE = b"""<!doctype html><video id=v autoplay muted></video><script>
const say=t=>fetch('/log',{method:'POST',body:t});
(async()=>{try{
 const md=navigator.mediaDevices, wait=ms=>new Promise(r=>setTimeout(r,ms));
 (await md.getUserMedia({video:true})).getTracks().forEach(t=>t.stop()); await wait(500);
 const d=(await md.enumerateDevices()).filter(x=>x.kind=='videoinput');
 await say('cameras '+JSON.stringify(d.map(x=>x.label)));
 for(const c of [...d,...d]){
  try{
   const s=await md.getUserMedia({video:{deviceId:{exact:c.deviceId},width:1280,height:720}});
   v.srcObject=s; let n=0, on=true; const f=()=>{n++; on&&v.requestVideoFrameCallback(f)}; v.requestVideoFrameCallback(f);
   await wait(1500); n=0; await wait(3000);
   await say(s.getVideoTracks()[0].label+': '+v.videoWidth+'x'+v.videoHeight+', '+(n/3).toFixed(1)+' frames/s shown');
   on=false; s.getTracks().forEach(t=>t.stop()); v.srcObject=null; await wait(300);
  }catch(e){await say(c.label+': error '+e)}
 }
}catch(e){await say('error '+e)} await say('done')})()</script>"""
done = threading.Event()
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self): self.send_response(200); self.send_header("Content-Type", "text/html"); self.end_headers(); self.wfile.write(PAGE)
    def do_POST(self):
        t = self.rfile.read(int(self.headers["Content-Length"])).decode(); self.send_response(204); self.end_headers()
        if t == "done": done.set()
        else: print(t, flush=True)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 8123), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
prof = tempfile.mkdtemp()
open(prof + "/user.js", "w").write('user_pref("media.navigator.permission.disabled", true);\nuser_pref("browser.shell.checkDefaultBrowser", false);\nuser_pref("datareporting.policy.dataSubmissionEnabled", false);\nuser_pref("toolkit.telemetry.enabled", false);\n')
p = subprocess.Popen(["firefox", "--headless", "--no-remote", "--profile", prof, "http://127.0.0.1:8123/"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
print("finished" if done.wait(60) else "no answer from the page"); p.terminate(); p.wait(); shutil.rmtree(prof, ignore_errors=True)
