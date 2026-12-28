// Compiled only into the temporary guest's loopback fixture. All destinations
// are already allowed in the offline A/B/C policy. No production URLs change.
#include <arpa/inet.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using std::string;

static bool put(int client,const string& bytes){
    for(size_t n=0;n<bytes.size();){
        auto sent=send(client,bytes.data()+n,bytes.size()-n,MSG_NOSIGNAL);
        if(sent<0&&errno==EINTR)continue;
        if(sent<=0)return false;
        n+=size_t(sent);
    }
    return true;
}
static const char page[]=R"HTML(<!doctype html><meta charset="utf-8">
<style>
body { background:#f2f5fb; margin:0; font:16px 'DejaVu Sans'; color:#203451 }
main { margin:24px 28px } h1{margin:0 0 8px; font: bold 24px/32px 'DejaVu Sans'}
p {margin:0 0 20px; color:#496283; font-size:14px}
a {display:inline-block; background:#315eee; text-decoration:none; text-align:center;
   color:white; font-weight:bold; width:168px; height:44px;line-height:44px;
   margin-right:12px; border-radius:10px}
section{height:64px}
</style><main><h1>Studio files</h1>
<p>Orbit &nbsp; / &nbsp; Offline download test</p>
<section><a href="/buffers">Get sample</a><a href="/media.mp4" download="notes.txt">Save notes</a><a href="/redirect">Redirect</a></section>
<section><a href="/slow">Slow transfer</a><a href="/missing">Broken transfer</a><a href="/buffers" target="_blank">New window</a></section>
<section><a href="/media.mp4" download="记录.txt">Save as UTF-8</a></section>
</main>
<iframe hidden src="/buffers"></iframe>
<script>setTimeout(()=>{let a=document.createElement('a');a.href='/buffers';a.download='automatic.bin';a.click()},240)</script>)HTML";

static void serve(int fd){
    timeval timeout{2,0};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    char buf[2048];
    string request;
    while(request.size()<8192&&request.find("\r\n\r\n")==request.npos){
        ssize_t n=recv(fd,buf,sizeof buf,0);
        if(n<=0)return;
        request.append(buf,n);
    }
    if(request.rfind("GET /",0)!=0)return;
    const string path=request.substr(4,request.find(' ',4)-4);
    const string end="\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n";
    if(path=="/redirect"){
        put(fd,"HTTP/1.1 302 Found\r\nLocation: /buffers\r\nContent-Length: 0"+end);return;
    }
    string head="HTTP/1.1 200 OK\r\nContent-Type: ",body;
    if(path=="/"){
        head+="text/html";body=page;
    }else if(path=="/media.mp4"){
        // No attachment or length. Exercise HTML's own download attribute
        // with a response whose final length isn't known until the last chunk.
        put(fd,head+"text/plain\r\nTransfer-Encoding: chunked"+end+
               "7\r\nNotes: \r\n1b\r\nOrbit download test / 8119\n\r\n0\r\n\r\n");
        return;
    }else if(path=="/slow"){
        put(fd,head+"application/octet-stream\r\nContent-Disposition: attachment; filename=slow.bin\r\nContent-Length: 2097152"+end);
        for(unsigned i=0;i<128&&put(fd,string(16384,char(i)));++i)usleep(125000);
        return;
    }else if(path=="/missing"){
        put(fd,head+"application/octet-stream\r\nContent-Disposition: attachment; filename=partial.bin\r\nContent-Length: 9000"+end+"short");
        return;
    }else if(path=="/buffers"){
        // A supported MIME type must still honor the attachment disposition.
        head+="text/plain\r\nContent-Disposition: attachment; filename=\"orbit-sample.bin\"";
        for(unsigned i=0;i<131109;++i)body+=char((i*13+i/43)%256);
    }else return;
    put(fd,head+"\r\nContent-Length: "+std::to_string(body.size())+end+body);
}
int main(int argc,char** argv){
    pid_t parent=argc==2?std::atoi(argv[1]):0;
    if(parent<=1||getuid()!=1003||parent!=getppid())return 1;
    int sock=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
    sockaddr_in addr{};
    addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);addr.sin_port=htons(8777);
    if(sock<0||bind(sock,reinterpret_cast<sockaddr*>(&addr),sizeof addr)||listen(sock,12))return 1;
    while(getppid()==parent){
        pollfd listener{sock,POLLIN,0};
        if(poll(&listener,1,100)<=0)continue;
        int client=accept(sock,nullptr,nullptr);
        if(client<0)continue;
        serve(client);
        close(client);
    }
}
