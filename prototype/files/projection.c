// Disposable guest experiment only. This serves two constant names and bytes.
// It is neither an application launcher nor an implementation of system.files.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/fuse.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { perror(#x); _exit(1); } } while (0)
enum { reader = 1011, outsider = 1010 };
static const char *const names[] = {"report.txt", "draft.txt"};
static const char body[] = "probe";

static struct fuse_attr attr(unsigned long long ino) {
    return (struct fuse_attr){.ino=ino, .uid=reader, .gid=reader, .nlink=1,
        .mode=ino==1 ? S_IFDIR|0500 : S_IFREG|0400, .size=ino==1 ? 0 : sizeof(body)-1};
}

static void reply(int fd, const struct fuse_in_header *in, int error, const void *data, size_t n) {
    struct fuse_out_header out = {.len=sizeof(out)+n, .error=-error, .unique=in->unique};
    struct iovec vec[] = {{&out,sizeof(out)}, {(void *)data,n}};
    CHECK(writev(fd,vec,n ? 2 : 1)==(ssize_t)out.len);
}

// No external filesystem paths or application-provided names are opened.
static void respond(int fd, const struct fuse_in_header *in, int count, int revoked) {
    const void *args=in+1;
    if (in->opcode==FUSE_FORGET || in->opcode==FUSE_BATCH_FORGET) return;
    if (in->opcode==FUSE_INIT) {
        struct fuse_init_out out={.major=7,.minor=31,.max_write=4096,.time_gran=1};
        return reply(fd,in,0,&out,sizeof(out));
    }
    if (in->opcode==FUSE_RELEASE || in->opcode==FUSE_RELEASEDIR || in->opcode==FUSE_FLUSH)
        return reply(fd,in,0,NULL,0);
    if (in->uid!=reader || revoked) return reply(fd,in,EACCES,NULL,0);
    switch (in->opcode) {
    case FUSE_LOOKUP:
        for (int i=0;i<count;i++) {
            if (in->nodeid!=1 || strcmp(args,names[i])) continue;
            struct fuse_entry_out out={.nodeid=2+i, .generation=1, .attr=attr(2+i)};
            return reply(fd,in,0,&out,sizeof(out));
        }
        return reply(fd,in,ENOENT,NULL,0);
    case FUSE_GETATTR: {
        struct fuse_attr_out out={.attr=attr(in->nodeid)};
        return reply(fd,in,0,&out,sizeof(out));
    }
    case FUSE_OPENDIR:
    case FUSE_OPEN: {
        struct fuse_open_out out={.fh=in->nodeid,.open_flags=in->opcode==FUSE_OPEN ? FOPEN_DIRECT_IO : 0};
        return reply(fd,in,0,&out,sizeof(out));
    }
    case FUSE_READDIR: {
        const struct fuse_read_in *q=args;
        _Alignas(8) char buf[256]={0};
        size_t used=0;
        for (int i=0;i<count;i++) {
            if (q->offset>(unsigned)i) continue;
            size_t n=strlen(names[i]), step=FUSE_DIRENT_ALIGN(FUSE_NAME_OFFSET+n);
            if (used+step>sizeof(buf) || used+step>q->size) break;
            struct fuse_dirent *d=(void *)(buf+used);
            d->ino=i+2; d->off=i+1; d->type=DT_REG; d->namelen=n;
            memcpy(d->name,names[i],n);
            used+=step;
        }
        return reply(fd,in,0,buf,used);
    }
    case FUSE_READ: {
        const struct fuse_read_in *q=args;
        if (q->offset>=sizeof(body)-1) return reply(fd,in,0,NULL,0);
        size_t left=sizeof(body)-1-q->offset;
        return reply(fd,in,0,body+q->offset,left<q->size ? left : q->size);
    }
    default: return reply(fd,in,ENOSYS,NULL,0);
    }
}

static void client(int control,int count) {
    pid_t other=fork();
    CHECK(other>=0);
    if (!other) {
        CHECK(setgroups(0,NULL)==0 && setgid(outsider)==0 && setuid(outsider)==0);
        CHECK(open("/sample/report.txt",O_RDONLY)<0 && errno==EACCES);
        _exit(0);
    }
    int status;
    CHECK(waitpid(other,&status,0)==other && WIFEXITED(status) && WEXITSTATUS(status)==0);
    CHECK(setgroups(0,NULL)==0 && setgid(reader)==0 && setuid(reader)==0);
    DIR *dir=opendir("/sample");
    CHECK(dir);
    unsigned seen=0;
    int entries=0;
    errno=0;
    for (struct dirent *d; (d=readdir(dir)); ) {
        if (!strcmp(d->d_name,names[0])) seen|=1;
        else if (!strcmp(d->d_name,names[1])) seen|=2;
        else CHECK(0);
        ++entries;
    }
    CHECK(errno==0 && !closedir(dir) && entries==count && seen==(count==1 ? 1u : 3u));
    CHECK(open("/sample/private.txt",O_RDONLY)<0 && errno==ENOENT);
    char text[sizeof(body)]={0};
    int draft=open("/sample/draft.txt",O_RDONLY);
    if (count==1) CHECK(draft<0 && errno==ENOENT);
    else CHECK(draft>=0 && read(draft,text,sizeof(text))==5 && !strcmp(text,body) && !close(draft));
    CHECK(open("/sample/report.txt",O_WRONLY)<0 && (errno==EACCES || errno==EROFS));
    int file=open("/sample/report.txt",O_RDONLY);
    CHECK(file>=0 && pread(file,text,sizeof(text),0)==5 && !strcmp(text,body));
    // The side channel is only a test barrier for a policy change.
    CHECK(write(control,"r",1)==1 && read(control,text,1)==1 && text[0]=='y');
    CHECK(pread(file,text,1,0)<0 && errno==EACCES);
    CHECK(open("/sample/report.txt",O_RDONLY)<0 && errno==EACCES);
    CHECK(!opendir("/sample") && errno==EACCES);
    close(file);
    _exit(0);
}

static void sample(int count) {
    int fd=open("/dev/fuse",O_RDWR|O_CLOEXEC), chan[2];
    CHECK(fd>=0 && !socketpair(AF_UNIX,SOCK_STREAM,0,chan));
    char opts[160];
    snprintf(opts,sizeof(opts),"fd=%d,rootmode=40000,user_id=%d,group_id=%d,default_permissions",fd,reader,reader);
    CHECK(!mount("fixture","/sample","fuse",MS_RDONLY|MS_NOEXEC|MS_NOSUID|MS_NODEV,opts));
    pid_t pid=fork();
    CHECK(pid>=0);
    if (!pid) {close(fd);close(chan[0]);client(chan[1],count);}
    close(chan[1]);
    int revoked=0;
    for (;;) {
        struct pollfd fds[]={{fd,POLLIN,0},{chan[0],POLLIN,0}};
        CHECK(poll(fds,2,5000)>0);
        if (fds[1].revents&POLLIN) {
            char command;
            ssize_t n=read(chan[0],&command,1);
            if (!n) break;
            CHECK(n==1 && command=='r' && !revoked);
            revoked=1;
            CHECK(write(chan[0],"y",1)==1);
        }
        if (fds[1].revents&POLLHUP) break;
        if (fds[0].revents&POLLIN) {
            _Alignas(8) char msg[65536];
            CHECK(read(fd,msg,sizeof(msg))>=(ssize_t)sizeof(struct fuse_in_header));
            respond(fd,(const void *)msg,count,revoked);
        }
    }
    int status;
    CHECK(waitpid(pid,&status,0)==pid && WIFEXITED(status) && WEXITSTATUS(status)==0 && revoked);
    close(chan[0]);
    CHECK(!umount2("/sample",MNT_DETACH));
    close(fd);
    printf("FILES entries=%d other-uid=denied sibling=denied write=denied revoke=reopen+existing-fd-denied\n",count);
}

int main(void) {
    int module=open("/test-fuse.ko",O_RDONLY|O_CLOEXEC);
    CHECK(module>=0 && !syscall(SYS_finit_module,module,"",0));
    close(module);
    CHECK(!mkdir("/sample",0755));
    sample(1);
    sample(2);
    return 0;
}
