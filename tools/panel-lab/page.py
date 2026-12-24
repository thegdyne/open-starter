# Opens a plugin's page and prints how much of a core the web process takes, frames a second, and how often each canvas is drawn.
# run.sh runs it.
import gi,re,sys,os,threading,http.server,mimetypes,time,glob,json
gi.require_version('WebKit2','4.1'); gi.require_version('Gtk','3.0')
from gi.repository import WebKit2,Gtk,GLib
R=sys.argv[1]+'/source/'; HOST=os.environ.get('HOST','')
PRE="{const e=document.createElement('style');e.textContent="+json.dumps(os.environ.get('CSS',''))+";document.head.append(e)}"+os.environ.get('JS','')
ui=[d for d in glob.glob(R+'capsules/*/ui') if '/example' not in d and os.path.exists(d+'/index.html')][0]
cap=open(os.path.dirname(ui)+'/Capsule.h').read(); W,H=[int(re.search('editor%s = (\\d+)'%k,cap)[1]) for k in ('Width','Height')]
class S(http.server.BaseHTTPRequestHandler):
    def log_message(*a): pass
    def do_GET(s):
        p=s.path.split('?')[0].lstrip('/') or 'index.html'; f=R+p if p.startswith('library/') else ui+'/'+p
        if HOST and p=='plugin/plugin.js': f=os.path.dirname(os.path.abspath(__file__))+'/'+HOST
        elif HOST and p.startswith('plugin/'): f=R+'ui/'+p[7:]
        elif p.startswith('plugin/'): f=''
        if not os.path.isfile(f): s.send_response(404); s.end_headers(); return
        d=open(f,'rb').read(); s.send_response(200); s.send_header('Content-Type',mimetypes.guess_type(f)[0] or 'text/plain'); s.send_header('Content-Length',str(len(d))); s.end_headers(); s.wfile.write(d)
srv=http.server.ThreadingHTTPServer(('127.0.0.1',0),S); threading.Thread(target=srv.serve_forever,daemon=True).start()
w=Gtk.Window(); w.set_default_size(W,H); v=WebKit2.WebView(); w.add(v); w.show_all(); v.get_settings().set_hardware_acceleration_policy(WebKit2.HardwareAccelerationPolicy.NEVER)
def cpu():
    n=0
    for p in glob.glob('/proc/[0-9]*/stat'):
        try: t=open(p).read()
        except OSError: continue
        if 'WebKitWebProces' in t: q=t.rsplit(')',1)[1].split(); n+=int(q[11])+int(q[12])
    return n/os.sysconf('SC_CLK_TCK')
st={}
def js(c,cb=None): v.evaluate_javascript(c,-1,None,None,None,cb)
def start(): js("window.STR=JSON.stringify;"+PRE+(";HOST.live()" if HOST else "")+";window.D={};for(const k of ['fillRect','drawImage','clearRect']){const p=CanvasRenderingContext2D.prototype,o=p[k];p[k]=function(...a){const n=this.canvas.id||this.canvas.className||this.canvas.closest('.v-foot')&&'neon'||this.canvas.closest('.v-square')&&'meter';if(n&&this.canvas._f!==F){this.canvas._f=F;D[n]=(D[n]||0)+1}return o.apply(this,a)}}window.F=0;(function f(){F++;requestAnimationFrame(f)})()"); GLib.timeout_add(1500,a); return False
def a(): st['c'],st['t']=cpu(),time.time(); js('window.F0=F;D={}'); GLib.timeout_add(6000,b); return False
def b():
    d=time.time()-st['t']; c=(cpu()-st['c'])/d*100
    js('STR([F-F0,D])',lambda o,r:((lambda q:print('%.0f%% of a core, %.0f frames a second, drawn a second: %s'%(c,q[0]/d,', '.join('%s %.0f'%(k,x/d) for k,x in q[1].items()))))(json.loads(v.evaluate_javascript_finish(r).to_string())),Gtk.main_quit())); return False
v.connect('load-changed',lambda _,e:e==WebKit2.LoadEvent.FINISHED and GLib.timeout_add(2500,start)); v.load_uri('http://127.0.0.1:%d/'%srv.server_port); GLib.timeout_add(40000,Gtk.main_quit); Gtk.main()
