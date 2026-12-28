#pragma once
// Called by the privileged launcher, never by the page or the UI. This empty
// dropbox is a sibling of /files/private. Its parent stays root-only. Only
// this session's blind scratch directory is projected into the WPE namespace.
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace orbit::staging {
constexpr const char* parent="/files/.orbit-incoming";
constexpr const char* drop="/files/.orbit-incoming/current";

inline bool writable(){
    int fd=open("/run/aios-files",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return false;
    struct stat stamp{},root{},disk{};
    struct statvfs vfs{};
    char data[37]{};
    bool valid=!fstat(fd,&stamp)&&S_ISREG(stamp.st_mode)&&!stamp.st_uid&&!(stamp.st_mode&0022)&&
        read(fd,data,sizeof data)==36&&data[3]=='W'&&!lstat("/",&root)&&!lstat("/files",&disk)&&
        S_ISDIR(disk.st_mode)&&!disk.st_uid&&!(disk.st_mode&0022)&&disk.st_dev!=root.st_dev&&
        !statvfs("/files",&vfs)&&!(vfs.f_flag&ST_RDONLY);
    close(fd);
    return valid;
}

// On a crash only the private spool may remain. Do not follow entries,
// traverse subdirectories, or reuse the directory if cleanup is incomplete.
inline bool prepare(bool create){
    if(!writable())return false;
    if(create&&mkdir(parent,0700)&&errno!=EEXIST)return false;
    struct stat top{},here{};
    if(lstat(parent,&top)||!S_ISDIR(top.st_mode)||top.st_uid||(top.st_mode&07777)!=0700)return false;
    if(!lstat(drop,&here)){
        if(!S_ISDIR(here.st_mode)||here.st_dev!=top.st_dev||
           (here.st_uid!=1002&&here.st_uid!=0))return false;
        DIR* d=opendir(drop);
        if(!d)return false;
        while(auto f=readdir(d)){
            struct stat entry{};
            if(!fstatat(dirfd(d),f->d_name,&entry,AT_SYMLINK_NOFOLLOW)&&
               S_ISREG(entry.st_mode)&&entry.st_uid==1002)
                unlinkat(dirfd(d),f->d_name,0);
        }
        closedir(d);
        if(rmdir(drop))return false;
    }else if(errno!=ENOENT)return false;
    return !create||(!mkdir(drop,0700)&&!chown(drop,1002,1000));
}
} // namespace orbit::staging
