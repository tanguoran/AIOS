#pragma once

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

// Only the root launcher can move a dedicated VirtIO NIC. The main network
// namespace, its DHCP lease and the Orbit proxy are never shared with clients.
namespace linuxnet {
inline int require(int result,const char* stage){
    if(result<0){
        std::fprintf(stderr,"Linux network stage=%s errno=%d\n",stage,errno);
        _exit(125);
    }
    return result;
}
inline int channel(){
    return require(socket(AF_NETLINK,SOCK_RAW|SOCK_CLOEXEC,NETLINK_ROUTE),"netlink");
}
inline unsigned address(const char* text){
    in_addr a{};
    if(inet_pton(AF_INET,text,&a)!=1)_exit(125);
    return a.s_addr;
}
template<class T> struct Change{
    nlmsghdr header{};
    T info{};
    unsigned char attributes[96]{};

    explicit Change(unsigned short type,unsigned short flags=0){
        header.nlmsg_len=NLMSG_LENGTH(sizeof(info));
        header.nlmsg_type=type;
        header.nlmsg_flags=NLM_F_REQUEST|NLM_F_ACK|flags;
        header.nlmsg_seq=1;
    }
    void attr(unsigned short kind,unsigned value){
        unsigned pos=NLMSG_ALIGN(header.nlmsg_len);
        if(pos+RTA_SPACE(sizeof(value))>sizeof(*this))_exit(125);
        auto* part=reinterpret_cast<rtattr*>(reinterpret_cast<unsigned char*>(this)+pos);
        part->rta_type=kind;
        part->rta_len=RTA_LENGTH(sizeof(value));
        std::memcpy(RTA_DATA(part),&value,sizeof(value));
        header.nlmsg_len=pos+part->rta_len;
    }
    void commit(int fd,const char* stage){
        sockaddr_nl kernel{};
        kernel.nl_family=AF_NETLINK;
        require(sendto(fd,this,header.nlmsg_len,0,reinterpret_cast<sockaddr*>(&kernel),sizeof(kernel)),stage);
        struct {nlmsghdr h;nlmsgerr result;unsigned char rest[512];} response{};
        int n=require(recv(fd,&response,sizeof(response),0),stage);
        if(n<int(NLMSG_LENGTH(sizeof(nlmsgerr)))||response.h.nlmsg_type!=NLMSG_ERROR||
           response.h.nlmsg_seq!=header.nlmsg_seq)_exit(125);
        if(response.result.error){
            errno=-response.result.error;
            require(-1,stage);
        }
    }
};
inline int device(unsigned char number,bool optional=false){
    int sock=require(socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0),"probe");
    const unsigned char mac[]={0x52,0x54,0,0x77,0x58,number};
    ifreq nic{};
    for(int i=0;i<100;i++){
        for(int n=1;n<=16;++n){
            std::snprintf(nic.ifr_name,sizeof nic.ifr_name,"eth%d",n);
            if(ioctl(sock,SIOCGIFHWADDR,&nic)||std::memcmp(nic.ifr_hwaddr.sa_data,mac,sizeof(mac)))continue;
            require(ioctl(sock,SIOCGIFINDEX,&nic),"index");
            close(sock);
            return nic.ifr_ifindex;
        }
        if(optional){close(sock);return -1;}
        usleep(50000);
    }
    errno=ENODEV;
    return require(-1,"dedicated interface");
}
inline void moveAndConfigure(int original,int index,unsigned char number){
    int ns=require(open("/proc/self/ns/net",O_RDONLY|O_CLOEXEC),"namespace");
    Change<ifinfomsg> move(RTM_NEWLINK);
    move.info.ifi_index=index;
    move.attr(IFLA_NET_NS_FD,ns);
    move.commit(original,"move");
    close(ns);
    close(original);
    index=device(number); // ifindex is local to the destination namespace
    int fd=channel();
    Change<ifinfomsg> up(RTM_NEWLINK);
    up.info.ifi_index=index;
    up.info.ifi_flags=up.info.ifi_change=IFF_UP;
    up.commit(fd,"up");
    constexpr auto add=NLM_F_CREATE|NLM_F_EXCL;
    Change<ifaddrmsg> local(RTM_NEWADDR,add);
    local.info.ifa_family=AF_INET;
    local.info.ifa_index=index;
    local.info.ifa_prefixlen=32;
    local.attr(IFA_LOCAL,address("10.73.0.15"));
    local.commit(fd,"address");

    // A /32 avoids a connected /24 that would bypass the private-address
    // blocks. Only the NAT resolver is reachable on-link. The virtual
    // gateway is a next hop, never a destination for application traffic.
    auto route=[&](const char* dest,int prefix,bool block,bool gateway){
        Change<rtmsg> r(RTM_NEWROUTE,add);
        r.info.rtm_family=AF_INET;
        r.info.rtm_table=RT_TABLE_MAIN;
        r.info.rtm_protocol=RTPROT_STATIC;
        r.info.rtm_scope=block||gateway?RT_SCOPE_UNIVERSE:RT_SCOPE_LINK;
        r.info.rtm_type=block?RTN_UNREACHABLE:RTN_UNICAST;
        r.info.rtm_dst_len=prefix;
        if(dest)r.attr(RTA_DST,address(dest));
        if(!block)r.attr(RTA_OIF,index);
        if(gateway){
            r.info.rtm_flags=RTNH_F_ONLINK;
            r.attr(RTA_GATEWAY,address("10.73.0.2"));
        }
        r.commit(fd,block?"exclude":gateway?"default":"resolver");
    };
    route("10.73.0.3",32,false,false);
    route(nullptr,0,false,true);
    struct Block{const char* base;int bits;};
    constexpr Block reserved[]={
        {"0.0.0.0",8},{"10.0.0.0",8},{"100.64.0.0",10},{"169.254.0.0",16},
        {"172.16.0.0",12},{"192.0.0.0",24},{"192.0.2.0",24},{"192.88.99.0",24},
        {"192.168.0.0",16},{"198.18.0.0",15},{"198.51.100.0",24},{"203.0.113.0",24},
        {"224.0.0.0",4},{"240.0.0.0",4}
    };
    for(auto b:reserved)route(b.base,b.bits,true,false);
    close(fd);
}
}
