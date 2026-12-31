/*
 * live.h - the simulator in a web browser (--live [PORT]), for trying an app
 * by hand: the mouse is the pen. Part of sim.c.
 *
 * A very small web server, for this computer only (127.0.0.1), that answers
 * while the app waits for an event:
 *   GET  /          the page
 *   GET  /screen?N  the picture, once it is newer than number N: its number,
 *                   the size, and one byte (gray) or three (colour) per pixel
 *   POST /events    lines "TYPE X Y PRESSURE TOOL", with the values of platform.h
 */
#ifndef MB_SIM_LIVE_H
#define MB_SIM_LIVE_H

#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#define LIVE_CLIENTS 16
#define LIVE_REQUEST (64 * 1024)

typedef struct {
	int   fd; /* 0: free */
	char *in;
	int   n;
	bool  waits; /* for a picture newer than `seen` */
	long  seen;
} LiveClient;

static LiveClient            g_client[LIVE_CLIENTS];
static int                   g_live = -1; /* the socket that listens */
static long                  g_picture = 1; /* its number */
static volatile sig_atomic_t g_stop;

static const char LIVE_PAGE[] =
"<!doctype html><html lang=en><meta charset=utf-8><title>inkapp simulator</title><style>"
"body{margin:0;background:#ddd;font:15px system-ui;text-align:center}"
"canvas{height:calc(100vh - 64px);background:#fff;touch-action:none;cursor:crosshair;box-shadow:0 1px 8px #0006}"
"p{margin:0;height:52px;display:flex;gap:16px;align-items:center;justify-content:center}</style>"
"<p id=bar><label><input type=radio name=t value=0 checked> Pen</label><label><input type=radio name=t value=finger> Finger (or hold Shift)</label>"
"<label><input type=radio name=t value=1> Eraser</label><label><input type=radio name=t value=2> Highlighter</label>"
"<button data-k=prev>&#9664; Page</button><button data-k=next>Page &#9654;</button></p><canvas id=c></canvas><script>"
"const c=document.getElementById('c'),g=c.getContext('2d'),bar=document.getElementById('bar');let seen=0,out=[],busy=false,down=null;"
"async function send(){if(busy)return;busy=true;while(out.length){const b=out.join('\\n');out=[];try{await fetch('/events',{method:'POST',body:b})}catch(e){}}busy=false}"
"function put(...a){out.push(a.join(' '));send()}"
"function at(e){const r=c.getBoundingClientRect();return[Math.round((e.clientX-r.left)*c.width/r.width),Math.round((e.clientY-r.top)*c.height/r.height)]}"
"c.onpointerdown=e=>{c.setPointerCapture(e.pointerId);const t=document.querySelector('input:checked').value;"
"down=e.shiftKey||e.pointerType=='touch'||t=='finger'?{b:FINGER,t:0}:{b:PEN,t:t};move(e,0)};"
"function move(e,k){if(down)put(down.b+k,...at(e),Math.round((e.pressure||.6)*255),down.t)}"
"c.onpointermove=e=>{for(const p of(e.getCoalescedEvents?.()||[e]))move(p,1)};"
"c.onpointerup=c.onpointercancel=e=>{move(e,2);down=null};"
"const key=k=>put(k=='next'?NEXT:PREV,0,0,0,0);bar.onclick=e=>e.target.dataset.k&&key(e.target.dataset.k);"
"onkeydown=e=>{if(e.key=='ArrowRight'||e.key=='PageDown')key('next');if(e.key=='ArrowLeft'||e.key=='PageUp')key('prev')};"
"(async()=>{for(;;){try{const r=await fetch('/screen?'+seen),b=await r.arrayBuffer(),h=new Int32Array(b,0,4),p=new Uint8Array(b,16);"
"seen=h[0];const w=h[1],n=w*h[2],s=h[3];if(c.width!=w){c.width=w;c.height=h[2]}const m=g.createImageData(w,h[2]),d=m.data;"
"for(let i=0;i<n;i++){d[4*i]=p[s*i];d[4*i+1]=p[s*i+(s>1)];d[4*i+2]=p[s*i+2*(s>1)];d[4*i+3]=255}g.putImageData(m,0,0)}"
"catch(e){bar.textContent='The app has closed. Start it again, then reload this page.';return}}})()</script></html>";

static void live_stop(int sig)
{
	(void) sig;
	g_stop = 1;
}

static bool live_open(int port)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t) port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	g_live = socket(AF_INET, SOCK_STREAM, 0);
	setsockopt(g_live, SOL_SOCKET, SO_REUSEADDR, &(int) { 1 }, sizeof(int));
	if (g_live < 0 || bind(g_live, (struct sockaddr *) &a, sizeof a) || listen(g_live, 16)) {
		LOG_ERR("cannot open port %d: is another simulator running?", port);
		return false;
	}
	signal(SIGPIPE, SIG_IGN);
	signal(SIGINT, live_stop);
	signal(SIGTERM, live_stop);
	fprintf(stderr, "\n  Open http://localhost:%d in a browser. Ctrl+C here to stop.\n\n", port);
	return true;
}

static void live_close(LiveClient *c)
{
	close(c->fd);
	free(c->in);
	*c = (LiveClient) { 0 };
}

static bool live_write(int fd, const void *data, size_t n)
{
	for (const char *p = data; n;) {
		ssize_t w = write(fd, p, n);
		if (w <= 0) return false;
		p += w, n -= (size_t) w;
	}
	return true;
}

static void live_answer(LiveClient *c, const char *type, const void *head, size_t nhead, const void *body, size_t nbody)
{
	char h[200];
	int  n = snprintf(h, sizeof h, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", type, nhead + nbody);
	if (live_write(c->fd, h, (size_t) n) && live_write(c->fd, head, nhead)) live_write(c->fd, body, nbody);
	live_close(c);
}

static void live_send_screen(LiveClient *c)
{
	size_t   n     = (size_t) g_screen->w * (size_t) g_screen->h;
	bool     tint  = canvas_has_tint(g_screen, rect_make(0, 0, g_screen->w, g_screen->h));
	int32_t  h[4]  = { (int32_t) g_picture, g_screen->w, g_screen->h, tint ? 3 : 1 };
	uint8_t *rgb   = tint ? sim_rgb(g_screen) : NULL;
	live_answer(c, "application/octet-stream", h, sizeof h, tint ? rgb : g_screen->px, tint ? 3 * n : n);
	free(rgb);
}

static void live_events(char *body)
{
	char *save = NULL;
	for (char *l = strtok_r(body, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
		int type, x, y, pressure, tool;
		if (sscanf(l, "%d %d %d %d %d", &type, &x, &y, &pressure, &tool) != 5 || type < EV_TOUCH_DOWN || type > EV_KEY_PREV) continue;
		if (g_qtail - g_qhead >= 4095) return;
		g_queue[g_qtail++ % 4096] = (Event) { .type = (EventType) type, .x = x, .y = y, .pressure = pressure, .tool = (PenTool) tool, .time = time_ms() };
	}
}

/* The page, with the numbers of platform.h in place of their names. */
static char *live_page(void)
{
	const struct { const char *name; int value; } N[] = { { "FINGER", EV_TOUCH_DOWN }, { "PEN", EV_PEN_DOWN }, { "NEXT", EV_KEY_NEXT }, { "PREV", EV_KEY_PREV } };
	StrBuf out = { 0 };
	for (const char *p = LIVE_PAGE; *p;) {
		size_t i = 0;
		while (i < MB_ARRAY_LEN(N) && strncmp(p, N[i].name, strlen(N[i].name))) i++;
		if (i < MB_ARRAY_LEN(N)) sb_appendf(&out, "%d", N[i].value), p += strlen(N[i].name);
		else sb_appendf(&out, "%c", *p++);
	}
	return out.data;
}

/* What has come from a browser; the request may not be whole yet. */
static void live_read(LiveClient *c)
{
	ssize_t got = read(c->fd, c->in + c->n, (size_t) (LIVE_REQUEST - 1 - c->n));
	if (got <= 0) {
		live_close(c);
		return;
	}
	c->n       += (int) got;
	c->in[c->n] = 0;
	char *body  = strstr(c->in, "\r\n\r\n"), *size = strcasestr(c->in, "\r\nContent-Length:");
	if (!body) return;
	body += 4;
	if (size && size < body && c->n - (body - c->in) < atol(size + 17)) return;
	if (str_starts_with(c->in, "POST /events")) {
		live_events(body);
		live_answer(c, "text/plain", "", 0, "", 0);
	} else if (sscanf(c->in, "GET /screen?%ld", &c->seen) == 1) c->waits = true;
	else if (str_starts_with(c->in, "GET / ")) {
		char *page = live_page();
		live_answer(c, "text/html; charset=utf-8", page, strlen(page), "", 0);
		free(page);
	} else live_answer(c, "text/plain", "", 0, "", 0);
}

static bool live_wait_event(Event *ev, int timeout_ms)
{
	uint32_t start = time_ms();
	for (;;) {
		if (g_stop) {
			*ev = (Event) { .type = EV_QUIT };
			return true;
		}
		if (g_qhead != g_qtail) {
			*ev = g_queue[g_qhead++ % 4096];
			return true;
		}
		struct pollfd p[LIVE_CLIENTS + 2] = { { .fd = g_live, .events = POLLIN }, { .fd = job_fd(), .events = POLLIN } };
		for (int i = 0; i < LIVE_CLIENTS; i++) {
			LiveClient *c = &g_client[i];
			if (c->fd && c->waits && g_picture != c->seen) live_send_screen(c);
			p[i + 2] = (struct pollfd) { .fd = c->fd ? c->fd : -1, .events = POLLIN };
		}
		int left = timeout_ms < 0 ? -1 : MB_MAX(0, timeout_ms - (int) (time_ms() - start));
		int n    = poll(p, LIVE_CLIENTS + 2, left);
		if (n == 0) return false;
		if (n < 0) continue; /* a signal */
		for (int i = 0; i < LIVE_CLIENTS; i++)
			if (g_client[i].fd && p[i + 2].revents) live_read(&g_client[i]);
		if (p[0].revents) {
			int fd = accept(g_live, NULL, NULL), i = 0;
			while (i < LIVE_CLIENTS && g_client[i].fd) i++;
			if (fd >= 0 && i < LIVE_CLIENTS) g_client[i] = (LiveClient) { .fd = fd, .in = xmalloc(LIVE_REQUEST) };
			else if (fd >= 0) close(fd);
		}
		if (p[1].revents && job_collect(ev)) return true;
	}
}

#endif
