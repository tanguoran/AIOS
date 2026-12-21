// Test-only HTTP fixture for test-orbit-media.py, inside the private guest netns.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#ifdef ORBIT_TEST_WEBM
#define CLIP_FORMAT "webm"
#else
#define CLIP_FORMAT "mp4"
#endif
#define CLIP_PATH "/media." CLIP_FORMAT

static const char page[] =
    "<!doctype html><meta charset=utf-8><title>Orbit playback test</title>"
    "<style>body{margin:24px;background:#f2f1ec;font:18px sans-serif}"
    "video{display:block;border:8px solid #932be5;margin:16px 0}"
    "button,a{display:inline-block;padding:12px 28px;color:white;"
    "font:18px sans-serif;border:0;text-decoration:none}</style>"
    "<span id=probe>Testing popup</span>"
    "<video id=clip width=320 height=180 src='" CLIP_PATH "' playsinline loop></video>"
    "<button id=play style='background:#006690'>Play</button> "
    "<button id=pause style='background:#bd5113'>Pause</button> "
    "<a style='background:#136753' href='/buffers' target='_blank'>Open details</a> "
    "<button id=openDetails style='background:#5e3a90'>Open via script</button>"
    "<p id=state>Waiting for input</p>"
    "<script>"
    "const probe=document.querySelector('#probe'),clip=document.querySelector('#clip'),"
    "state=document.querySelector('#state');"
    "if(!window.open('/missing','_blank')){probe.style.background='#8fe276';"
    "probe.textContent='Automatic popup blocked'}"
    "function failed(e){state.style.background='#e50069';"
    "state.textContent='Playback failed: '+(clip.error?.message||e.name||'unknown')}"
    "clip.onerror=failed;"
    "clip.onplaying=()=>{state.textContent='Playing';state.style.background='#a9dfdf'};"
    "clip.onpause=()=>{state.textContent='Paused';state.style.background='#f5db81'};"
    "document.querySelector('#play').onclick=()=>clip.play().catch(failed);"
    "document.querySelector('#pause').onclick=()=>clip.pause();"
    "document.querySelector('#openDetails').onclick=()=>window.open('/buffers','_blank');"
    "</script>";

static void respond(int fd, const char *request, int video, long size) {
    static const char get_clip[] = "GET " CLIP_PATH " ";
    if (!strncmp(request, get_clip, sizeof(get_clip) - 1)) {
        // WebKit may probe just two bytes before requesting the rest.
        const char *range = strcasestr(request, "\r\nRange: bytes=");
        long first = 0, last = size - 1;
        if (range) {
            if (sscanf(range + strlen("\r\nRange: bytes="), "%ld-%ld", &first, &last) < 1 ||
                first < 0 || first >= size || last < first) {
                dprintf(fd, "HTTP/1.1 416 Range Not Satisfiable\r\n"
                            "Content-Range: bytes */%ld\r\nConnection: close\r\n\r\n", size);
                return;
            }
            if (last >= size) last = size - 1;
            dprintf(fd, "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes %ld-%ld/%ld\r\n",
                    first, last, size);
        } else {
            dprintf(fd, "HTTP/1.1 200 OK\r\n");
        }
        dprintf(fd, "Content-Type: video/" CLIP_FORMAT "\r\nAccept-Ranges: bytes\r\n"
                    "Content-Length: %ld\r\nConnection: close\r\n\r\n", last - first + 1);
        off_t offset = first;
        while (offset <= last && sendfile(fd, video, &offset, last - offset + 1) > 0) {}
        return;
    }
    const char *body = NULL;
    if (!strncmp(request, "GET / ", 6)) body = page;
    if (!strncmp(request, "GET /buffers ", 13))
        body = "<!doctype html><body style='background:#4a2382;color:white'>Details</body>";
    dprintf(fd, "HTTP/1.1 %s\r\nConnection: close\r\nContent-Type: text/html\r\n"
                "Cache-Control: no-store\r\nContent-Length: %zu\r\n\r\n%s",
            body ? "200 OK" : "404 Not Found", body ? strlen(body) : 0, body ? body : "");
}

int main(int argc, char **argv) {
    if (argc != 2 || getuid() != 1003) return 1;
    pid_t owner = atoi(argv[1]);
    if (owner <= 1 || owner != getppid()) return 1;
    signal(SIGPIPE, SIG_IGN);
    int video = open(CLIP_PATH, O_RDONLY);
    long size = lseek(video, 0, SEEK_END);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(8777),
                               .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    if (size <= 0 || bind(fd, (struct sockaddr *)&addr, sizeof addr) || listen(fd, 8)) return 1;
    while (owner == getppid()) {
        struct pollfd listener = {.fd = fd, .events = POLLIN};
        if (poll(&listener, 1, 100) <= 0) continue;
        int client = accept(fd, NULL, NULL);
        if (client < 0) continue;
        struct timeval timeout = {.tv_sec = 2};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
        char request[8192] = {0};
        size_t used = 0;
        while (used < sizeof request - 1) {
            ssize_t n = read(client, request + used, sizeof request - 1 - used);
            if (n <= 0) break;
            used += n;
            if (strstr(request, "\r\n\r\n")) {
                respond(client, request, video, size);
                break;
            }
        }
        close(client);
    }
    return 0;
}
