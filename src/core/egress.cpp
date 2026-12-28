#include "egress.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <unistd.h>

namespace stellar {
namespace fs = std::filesystem;

namespace {

constexpr const char* kNetwork = "stellar-sealed";
constexpr const char* kProxy = "stellar-egress";
constexpr int kPort = 8877;

std::string run(const std::string& command) {
    std::string out;
    if (FILE* pipe = popen((command + " 2>&1").c_str(), "r")) {
        std::array<char, 512> part{};
        while (fgets(part.data(), static_cast<int>(part.size()), pipe)) out += part.data();
        pclose(pipe);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
}

std::string quoted(const std::string& text) {
    std::string out = "'";
    for (const char c : text) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// The proxy, twice: whichever the image can run. Each reads /egress.allow, answers CONNECT and plain HTTP
// for the hosts in it on ports 443 and 80, and refuses the rest with 403, saying so on its output.
constexpr const char* kNode = R"JS(const net=require('net'),fs=require('fs');
const allow=fs.readFileSync('/egress.allow','utf8').split('\n').map(l=>l.trim().toLowerCase()).filter(l=>l&&!l.startsWith('#'));
const ok=h=>{h=h.toLowerCase().replace(/\.$/,'');return allow.some(a=>h===a||(a.startsWith('.')&&h.endsWith(a)));};
net.createServer(c=>{
  let buf=Buffer.alloc(0);
  const refuse=(h,p)=>{console.log('refused',h,p);c.end('HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n');};
  const onData=d=>{
    buf=Buffer.concat([buf,d]);
    const end=buf.indexOf('\r\n\r\n');
    if(end<0){ if(buf.length>65536) c.destroy(); return; }
    c.removeListener('data',onData);
    const line=buf.slice(0,buf.indexOf('\r\n')).toString('latin1').split(' ');
    const tunnel=(line[0]||'').toUpperCase()==='CONNECT';
    let host='',port=0,first=null;
    try{
      if(tunnel){const i=line[1].lastIndexOf(':');host=line[1].slice(0,i);port=parseInt(line[1].slice(i+1))||443;first=buf.slice(end+4);}
      else{const u=new URL(line[1]);if(u.protocol==='http:'){host=u.hostname;port=parseInt(u.port)||80;}first=buf;}
    }catch(e){}
    if(!host||!ok(host)||(port!==80&&port!==443)) return refuse(host,port);
    const up=net.connect(port,host,()=>{
      if(tunnel) c.write('HTTP/1.1 200 Connection Established\r\n\r\n');
      if(first&&first.length) up.write(first);
      c.pipe(up); up.pipe(c);
    });
    up.on('error',()=>c.destroy()); c.on('error',()=>up.destroy());
  };
  c.on('data',onData); c.on('error',()=>{});
}).listen(8877,'0.0.0.0');
)JS";

constexpr const char* kPython = R"PY(import asyncio
from urllib.parse import urlsplit
allow=[l.strip().lower() for l in open('/egress.allow') if l.strip() and not l.startswith('#')]
def ok(host):
    host=host.lower().rstrip('.')
    return any(host==a or (a.startswith('.') and host.endswith(a)) for a in allow)
async def pipe(r,w):
    try:
        while True:
            d=await r.read(65536)
            if not d: break
            w.write(d); await w.drain()
    except Exception: pass
    finally:
        try: w.close()
        except Exception: pass
async def serve(r,w):
    try:
        head=await asyncio.wait_for(r.readuntil(b'\r\n\r\n'),30)
        line=head.split(b'\r\n',1)[0].decode('latin1').split(' ')
        host='';port=0;first=b''
        if line[0].upper()=='CONNECT':
            host,_,p=line[1].rpartition(':'); port=int(p or 443)
        else:
            u=urlsplit(line[1])
            if u.scheme=='http': host=u.hostname or ''; port=u.port or 80
            first=head
        if not host or not ok(host) or port not in (80,443):
            print('refused',host,port,flush=True)
            w.write(b'HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n'); await w.drain(); w.close(); return
        ur,uw=await asyncio.wait_for(asyncio.open_connection(host,port),20)
        if first: uw.write(first); await uw.drain()
        else: w.write(b'HTTP/1.1 200 Connection Established\r\n\r\n'); await w.drain()
        await asyncio.gather(pipe(r,uw),pipe(ur,w))
    except Exception:
        try: w.close()
        except Exception: pass
async def main():
    s=await asyncio.start_server(serve,'0.0.0.0',8877)
    async with s: await s.serve_forever()
asyncio.run(main())
)PY";

}  // namespace

std::vector<std::string> egress_usual(const std::string& harness) {
    std::vector<std::string> hosts;
    if (harness.empty() || harness == "claude") hosts = {"anthropic.com", ".anthropic.com", "claude.ai", ".claude.ai", "claude.com", ".claude.com"};
    else if (harness == "codex") hosts = {"openai.com", ".openai.com", "chatgpt.com", ".chatgpt.com"};
    else if (harness == "kimi") hosts = {".moonshot.ai", ".moonshot.cn", ".kimi.com"};
    else if (harness == "grok") hosts = {"x.ai", ".x.ai"};
    else if (harness == "cursor") hosts = {".cursor.sh", ".cursor.com"};
    else if (harness == "copilot") hosts = {".githubcopilot.com"};
    else if (harness == "antigravity") hosts = {".googleapis.com", ".google.com"};
    for (const char* host : {"github.com", ".github.com", ".githubusercontent.com", "registry.npmjs.org", "pypi.org", "files.pythonhosted.org",
                             "crates.io", ".crates.io", "proxy.golang.org", "sum.golang.org"}) hosts.emplace_back(host);
    return hosts;
}

bool egress_allows(const std::vector<std::string>& allowed, const std::string& name) {
    auto host = lower(name);
    while (!host.empty() && host.back() == '.') host.pop_back();
    for (const auto& raw : allowed) {
        const auto rule = lower(raw);
        if (rule.empty()) continue;
        if (host == rule) return true;
        if (rule[0] == '.' && host.size() > rule.size() && host.compare(host.size() - rule.size(), rule.size(), rule) == 0) return true;
    }
    return false;
}

Egress egress_read(const fs::path& folder) {
    Egress egress;
    try {
        const auto data = nlohmann::json::parse(read_file(folder / "egress.json"));
        egress.network = data.value("network", "");
        egress.proxy = data.value("proxy", "");
        egress.note = data.value("note", "");
    } catch (const std::exception&) {
    }
    return egress;
}

void egress_write(const fs::path& folder, const Egress& egress) {
    std::error_code error;
    if (egress.network.empty() && egress.note.empty()) {
        fs::remove(folder / "egress.json", error);
        return;
    }
    fs::create_directories(folder, error);
    try { write_file(folder / "egress.json", nlohmann::json{{"network", egress.network}, {"proxy", egress.proxy}, {"note", egress.note}}.dump(2) + "\n"); } catch (const std::exception&) {}
}

Egress egress_ensure(const std::string& image, const std::vector<std::string>& allowed, const fs::path& folder) {
    Egress egress;
    egress.network = kNetwork;
    std::string list;
    for (const auto& host : allowed) list += lower(host) + "\n";
    const auto mark = std::to_string(std::hash<std::string>{}(list + "|" + image));
    // The proxy as it was left: still running, from the same image and the same list.
    if (run(std::string("docker inspect -f '{{.State.Running}} {{index .Config.Labels \"stellar.allow\"}}' ") + kProxy) == "true " + mark &&
        run(std::string("docker network inspect -f '{{.Internal}}' ") + kNetwork) == "true") {
        egress.proxy = std::string("http://") + kProxy + ":" + std::to_string(kPort);
        return egress;
    }
    std::error_code error;
    const auto files = folder / "egress";
    fs::create_directories(files, error);
    try {
        write_file(files / "egress.js", kNode);
        write_file(files / "egress.py", kPython);
        write_file(files / "egress.allow", list);
    } catch (const std::exception& failed) {
        egress.note = std::string("The filter's files could not be written: ") + failed.what();
        return egress;
    }
    if (run(std::string("docker network inspect -f '{{.Internal}}' ") + kNetwork) != "true") {
        run(std::string("docker network rm ") + kNetwork);
        const auto made = run(std::string("docker network create --internal ") + kNetwork);
        if (run(std::string("docker network inspect -f '{{.Internal}}' ") + kNetwork) != "true") {
            egress.note = "Docker could not make the network sealed ones work on: " + made.substr(0, 200);
            return egress;
        }
    }
    run(std::string("docker rm -f ") + kProxy);
    const auto mount = [&](const char* name) { return " -v " + quoted((files / name).string() + ":/" + name + ":ro"); };
    const auto started = run("docker run -d --rm --name " + std::string(kProxy) + " --label stellar.allow=" + mark +
        " --cap-drop ALL --security-opt no-new-privileges --user " + std::to_string(getuid()) + ":" + std::to_string(getgid()) +
        mount("egress.js") + mount("egress.py") + mount("egress.allow") + " --entrypoint sh " + quoted(image) +
        " -c 'if command -v node >/dev/null 2>&1; then exec node /egress.js; elif command -v python3 >/dev/null 2>&1; then exec python3 /egress.py; else exit 97; fi'");
    run(std::string("docker network connect ") + kNetwork + " " + kProxy);
    usleep(700 * 1000);
    if (run(std::string("docker inspect -f '{{.State.Running}}' ") + kProxy) != "true") {
        egress.note = "The filter could not start in " + image + " (it needs node or python3 in the image): sealed ones reach nothing until it does. " + started.substr(0, 160);
        return egress;
    }
    egress.proxy = std::string("http://") + kProxy + ":" + std::to_string(kPort);
    return egress;
}

void egress_stop() {
    run(std::string("docker rm -f ") + kProxy);
    run(std::string("docker network rm ") + kNetwork);
}

}  // namespace stellar
