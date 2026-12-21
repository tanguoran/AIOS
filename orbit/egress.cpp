// HTTPS transport for Orbit Web. Only the socket inherited from the private
// browser namespace accepts requests. No shell, model, cookie or TLS access.
#include "egress.hpp"
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
bool sendAll(int fd,std::string_view bytes) {
    while(!bytes.empty()){
        auto n=send(fd,bytes.data(),bytes.size(),MSG_NOSIGNAL);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        bytes.remove_prefix(size_t(n));
    }
    return true;
}
int dial(const std::string& name) {
    addrinfo hints{},*answers=nullptr;
    hints.ai_family=AF_INET;
    hints.ai_socktype=SOCK_STREAM;
    hints.ai_flags=AI_NUMERICSERV;
    int rc=getaddrinfo(name.c_str(),"443",&hints,&answers);
    if(rc)return -1;
    int result=-1;
    int tries=0;
    for(auto* a=answers;a&&tries<3;a=a->ai_next){
        if(a->ai_family!=AF_INET||a->ai_addrlen!=sizeof(sockaddr_in))continue;
        auto* address=reinterpret_cast<const sockaddr_in*>(a->ai_addr);
        // Use this very sockaddr for connect. Never resolve again after checking.
        if(!orbit::internetIPv4(ntohl(address->sin_addr.s_addr)))continue;
        ++tries;
        int fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
        if(fd<0)break;
        bool ok=connect(fd,a->ai_addr,a->ai_addrlen)==0;
        if(!ok&&errno==EINPROGRESS){
            pollfd ready{fd,POLLOUT,0};
            int err=0;
            socklen_t size=sizeof err;
            ok=poll(&ready,1,4500)>0 && !getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&size) && !err;
        }
        if(ok && !fcntl(fd,F_SETFL,0)){result=fd;break;}
        close(fd);
    }
    freeaddrinfo(answers);
    return result;
}

void handle(int client) {
    alarm(10);
    std::string request;
    char bytes[16384];
    do {
        auto n=recv(client,bytes,8192-request.size(),0);
        if(n<=0)return;
        request.append(bytes,size_t(n));
    }while(request.find("\r\n\r\n")==request.npos);
    auto name=orbit::connectHost(request);
    if(name.empty()){
        sendAll(client,"HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n");
        return;
    }
    alarm(25);
    int upstream=dial(name);
    if(upstream<0){
        sendAll(client,"HTTP/1.1 502 Bad Gateway\r\nConnection: close\r\n\r\n");
        return;
    }
    if(!sendAll(client,"HTTP/1.1 200 Connection Established\r\n\r\n"))return;
    alarm(0);
    timeval timeout{20,0};
    for(int fd:{client,upstream})
        if(setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout))return;
    pollfd ends[]={{client,POLLIN,0},{upstream,POLLIN,0}};
    while(poll(ends,2,60000)>0){
        for(int i=0;i<2;++i){
            if(!ends[i].revents)continue;
            auto n=recv(ends[i].fd,bytes,sizeof bytes,0);
            if(n<=0||!sendAll(ends[1-i].fd,{bytes,size_t(n)}))return;
        }
    }
}
}

// Each worker has bounded headers, deadlines and two connected sockets.
// It inherits neither the listening endpoint nor a browser descriptor.
int main(int argc,char** argv) {
    if(argc!=3||getuid()!=1003||getgid()!=1003)return 1;
    int listener=std::atoi(argv[1]);
    pid_t owner=std::atoi(argv[2]),parent=getpid();
    sockaddr_in addr{};
    socklen_t size=sizeof addr;
    if(listener<3||owner<=1||getppid()!=owner||
       getsockname(listener,reinterpret_cast<sockaddr*>(&addr),&size)||
       addr.sin_family!=AF_INET||addr.sin_addr.s_addr!=htonl(INADDR_LOOPBACK)||
       addr.sin_port!=htons(8877))return 1;
    int active=0;
    while(getppid()==owner){
        while(waitpid(-1,nullptr,WNOHANG)>0)--active;
        pollfd p{listener,POLLIN,0};
        if(poll(&p,1,100)<=0)continue;
        int peer=accept4(listener,nullptr,nullptr,SOCK_CLOEXEC);
        if(peer<0)continue;
        if(active<32){
            pid_t pid=fork();
            if(pid==0){
                close(listener);
                if(prctl(PR_SET_PDEATHSIG,SIGTERM)||getppid()!=parent)_exit(1);
                handle(peer);
                _exit(0);
            }
            if(pid>0)++active;
        }
        close(peer);
    }
    return 0;
}
