// Network namespace-local, read-only HTTP fixtures. No Canvas or browser API.
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <poll.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cstdio>

namespace {
std::string page(bool detail) {
    std::string html=R"HTML(<!doctype html><html lang="en"><meta charset="utf-8">
<title>Signal Lab</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#faf9f5;color:#183733;font:16px 'DejaVu Sans',sans-serif}
main{max-width:880px;margin:auto;padding:24px 40px 80px}header{display:flex;align-items:center;justify-content:space-between;border-bottom:1px solid #c7d3cb;padding-bottom:18px}
i{display:inline-block;background:#fa6e47;width:15px;height:15px;border-radius:50%;vertical-align:-1px;margin-right:9px}
small{font:bold 11px 'DejaVu Sans';letter-spacing:1.8px;color:#54756a}
h1{font:normal 46px/1.14 'DejaVu Serif';margin:18px 0 8px;letter-spacing:-1.7px}
p{color:#4c645e;line-height:1.6;max-width:630px;margin:10px 0 18px}
section{border-top:1px solid #d1dad2;padding:18px 0;margin:22px 0}
a,button{font:bold 14px 'DejaVu Sans';cursor:pointer;text-decoration:none;display:inline-block;padding:12px 18px;border-radius:8px;border:0;background:#17584e;color:white}
button{background:#d5ebe0;color:#125349;margin-left:12px}
input{padding:11px 13px;border-radius:7px;background:white;border:1px solid #9cafaa;font:15px 'DejaVu Sans';width:70%}
.pipeline{display:flex;align-items:center;gap:12px;border-radius:14px;background:#e8eee8;padding:20px;margin:22px 0}
.node{background:#fff;padding:15px 20px;border-radius:7px;flex:1;text-align:center;font-weight:bold;font-size:14px}
.node:last-child{color:#fff;background:#cc532e}
</style><main><header><strong><i></i>Signal Lab</strong><small>CAMERA SYSTEMS &nbsp; / &nbsp; 01</small></header>)HTML";
    html+=detail?R"HTML(<h1>Inside the buffer queue</h1>
<p>Capture and display work at different speeds. A queue keeps frames available while the next exposure is in progress.</p>
<a href="/">Back to overview</a>)HTML":R"HTML(<h1>From sensor to screen</h1>
<p>Follow a frame through a Linux camera pipeline. Explore how the capture driver shares memory with the preview.</p>
<a href="/buffers">Explore buffers &#8594;</a>)HTML";
    html+=R"HTML(<button id="step" onclick="this.textContent='Frame '+(++n);document.getElementById('out').textContent='Buffer '+(n%3)">Advance frame</button>
<div class="pipeline"><div class="node">Sensor</div>&#8594;<div class="node">ISP</div>&#8594;<div class="node" id="out">Buffer 0</div></div>
<input placeholder="Type a note to check focus" aria-label="Test input" autocomplete="off"><script>let n=0;</script>
<section><small>01 &nbsp; / &nbsp; CAPTURE</small><h2>Exposure and readout</h2><p>A camera collects light during the exposure interval. The sensor reads out that frame before it is available to the next stage.</p></section>
<section><small>02 &nbsp; / &nbsp; MEMORY</small><h2>Sharing a frame</h2><p>A file descriptor can refer to a shared DMA buffer. Synchronization prevents readers from seeing a partially written image.</p></section>
<section><small>03 &nbsp; / &nbsp; DISPLAY</small><h2>Presentation</h2><p>Completion of a software copy alone does not tell us when a physical display scanned out the image.</p></section>
</main></html>)HTML";
    return html;
}
}
int main(int argc,char** argv) {
    if(argc!=2||getuid()!=1003)return 1;
    pid_t owner=std::atoi(argv[1]);
    if(owner<=1||owner!=getppid())return 1;
    int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
    sockaddr_in addr{};
    addr.sin_family=AF_INET;
    addr.sin_port=htons(8777);
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(fd<0||bind(fd,reinterpret_cast<sockaddr*>(&addr),sizeof addr)<0||listen(fd,12)<0)return 1;
    // The runtime drops to a separate UID. A cross-UID parent-death signal
    // alone cannot guarantee teardown of this private listener.
    while(getppid()==owner){
        pollfd listener{fd,POLLIN,0};
        if(poll(&listener,1,100)<=0)continue;
        int client=accept(fd,nullptr,nullptr);
        if(client<0)continue;
        timeval deadline{2,0};
        setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&deadline,sizeof deadline);
        std::string line;
        char data[1024];
        while(line.size()<8192 && line.find("\r\n\r\n")==std::string::npos){
            auto n=recv(client,data,sizeof data,0);
            if(n<0 && errno==EINTR)continue;
            if(n<=0)break;
            line.append(data,n);
        }
        // WebKit may open a speculative connection before it has a request.
        // Never queue a 404 for an idle socket or an incomplete header. The
        // next real navigation could otherwise consume it as its own result.
        if(line.find("\r\n\r\n")==std::string::npos) {
            close(client);
            continue;
        }
        auto path=line.rfind("GET /",0)==0?line.substr(4,line.find(' ',4)-4):"";
        bool redirect=path=="/redirect";
        if(path=="/slow")usleep(900000);
        bool ok=path=="/buffers"||path=="/"||path=="/slow";
        std::string body=ok?page(path=="/buffers"):"<h1>Not found</h1>";
        std::string head=redirect?"302 Found\r\nLocation: /buffers":(ok?"200 OK":"404 Not Found");
        std::string reply="HTTP/1.1 "+head+"\r\nConnection: close\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; form-action 'none'; base-uri 'none'\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n"+body;
        for(size_t i=0;i<reply.size();){
            auto n=send(client,reply.data()+i,reply.size()-i,MSG_NOSIGNAL);
            if(n<=0)break;
            i+=n;
        }
        close(client);
    }
}
