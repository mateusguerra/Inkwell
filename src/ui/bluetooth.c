/* bluetooth: E Ink Bluetooth keyboard manager talking to bt-hid over
 * /run/own/bt.sock. Shows real controller state, paired keyboards, and
 * discovered devices with large touch targets and minimal refreshes. */
#include "ui.h"
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>

#define BT_SOCK "/run/own/bt.sock"
#define MAX_DEV 16

typedef struct {
    char addr[32], name[96], protocol[16];
    int connected, auto_reconnect, rssi;
} bt_dev;

static char bt_state[32] = "unavailable";
static char bt_error[160] = "bt-hid service not running";
static char bt_pin[16];
static bt_dev paired[MAX_DEV], avail[MAX_DEV];
static int npaired, navail;

static rect toggle_btn, scan_btn;
static rect p_act_btn[MAX_DEV], p_forget_btn[MAX_DEV], a_pair_btn[MAX_DEV];

static int bt_cmd(const char *cmd, char *out, int out_sz) {
    out[0] = 0;
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct timeval tv = {5, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    snprintf(addr.sun_path, sizeof addr.sun_path, BT_SOCK);
    if (connect(s, (struct sockaddr *)&addr, sizeof addr) < 0) { close(s); return -1; }
    size_t len = strlen(cmd);
    if (write(s, cmd, len) != (ssize_t)len || write(s, "\n", 1) != 1) { close(s); return -1; }
    int pos = 0;
    while (pos < out_sz - 1) {
        ssize_t n = read(s, out + pos, out_sz - 1 - pos);
        if (n <= 0) break;
        pos += (int)n;
    }
    out[pos] = 0;
    close(s);
    return 0;
}

/* Start the background service only when the owner opens this app. This
 * keeps Bluetooth's Python stack and kernel module out of the boot path. */
static int ensure_service(void) {
    char resp[64];
    if (bt_cmd("STATUS", resp, sizeof resp) == 0) return 0;

    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        int log = open("/mnt/us/linux/bt-hid.log", O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (log >= 0) { dup2(log, STDOUT_FILENO); dup2(log, STDERR_FILENO); close(log); }
        execl("/usr/bin/python3", "python3", "/usr/local/bin/bt-hid", "daemon", (char *)0);
        _exit(127);
    }
    if (pid < 0) return -1;

    for (int i = 0; i < 40; i++) {
        usleep(100000);
        if (bt_cmd("STATUS", resp, sizeof resp) == 0) return 0;
    }
    return -1;
}

static void refresh_status(void) {
    char buf[8192];
    npaired = navail = 0;
    bt_pin[0] = 0;
    if (bt_cmd("STATUS", buf, sizeof buf) < 0) {
        snprintf(bt_state, sizeof bt_state, "unavailable");
        snprintf(bt_error, sizeof bt_error, "bt-hid service not running");
        return;
    }
    char *p = buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        if (!strncmp(p, "STATE ", 6)) {
            char *s = p + 6, *sp = strchr(s, ' ');
            if (sp) {
                *sp = 0;
                snprintf(bt_state, sizeof bt_state, "%s", s);
                char *sp2 = strchr(sp + 1, ' ');
                snprintf(bt_error, sizeof bt_error, "%s", sp2 ? sp2 + 1 : "");
            } else {
                snprintf(bt_state, sizeof bt_state, "%s", s);
                bt_error[0] = 0;
            }
        } else if (!strncmp(p, "PIN ", 4)) {
            snprintf(bt_pin, sizeof bt_pin, "%s", p + 4);
        } else if (!strncmp(p, "PAIRED ", 7) && npaired < MAX_DEV) {
            bt_dev *d = &paired[npaired];
            memset(d, 0, sizeof *d);
            char *a = p + 7, *t1 = strchr(a, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : 0, *t3 = t2 ? strchr(t2 + 1, '\t') : 0, *t4 = t3 ? strchr(t3 + 1, '\t') : 0;
            if (t1 && t2 && t3) {
                *t1 = *t2 = *t3 = 0;
                if (t4) *t4 = 0;
                snprintf(d->addr, sizeof d->addr, "%s", a);
                snprintf(d->name, sizeof d->name, "%s", t1 + 1);
                d->connected = atoi(t2 + 1);
                d->auto_reconnect = atoi(t3 + 1);
                snprintf(d->protocol, sizeof d->protocol, "%s", t4 ? t4 + 1 : "ble");
                npaired++;
            }
        } else if (!strncmp(p, "AVAIL ", 6) && navail < MAX_DEV) {
            bt_dev *d = &avail[navail];
            memset(d, 0, sizeof *d);
            char *a = p + 6, *t1 = strchr(a, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : 0, *t3 = t2 ? strchr(t2 + 1, '\t') : 0;
            if (t1 && t2) {
                *t1 = *t2 = 0;
                if (t3) *t3 = 0;
                snprintf(d->addr, sizeof d->addr, "%s", a);
                snprintf(d->name, sizeof d->name, "%s", t1 + 1);
                d->rssi = atoi(t2 + 1);
                snprintf(d->protocol, sizeof d->protocol, "%s", t3 ? t3 + 1 : "ble");
                navail++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static void draw(void) {
    header("Bluetooth");
    int enabled = strcmp(bt_state, "disabled") != 0;
    int scanning = strcmp(bt_state, "scanning") == 0;
    int connecting = strcmp(bt_state, "connecting") == 0;
    int avail_hw = strcmp(bt_state, "unavailable") != 0;

    char st_line[160], fit[160];
    if (!strcmp(bt_state, "connected")) snprintf(st_line, sizeof st_line, "Status: Connected");
    else if (scanning) snprintf(st_line, sizeof st_line, "Status: Scanning for keyboards...");
    else if (!strcmp(bt_state, "starting")) snprintf(st_line, sizeof st_line, "Status: Starting Bluetooth...");
    else if (!strcmp(bt_state, "connecting")) snprintf(st_line, sizeof st_line, "Status: Connecting...");
    else if (!strcmp(bt_state, "stopped")) snprintf(st_line, sizeof st_line, "Status: Not started");
    else if (!strcmp(bt_state, "idle")) snprintf(st_line, sizeof st_line, "Status: Ready");
    else if (!strcmp(bt_state, "disabled")) snprintf(st_line, sizeof st_line, "Status: Disabled");
    else snprintf(st_line, sizeof st_line, "Status: Unavailable (%s)", bt_error[0] ? bt_error : "no controller");

    text_fit(&f_ui_bold, 34, st_line, W - 2 * MARGIN, fit, sizeof fit);
    text(&f_ui_bold, 34, MARGIN, 185, fit, BLACK);
    if (connecting && bt_pin[0]) {
        /* Pairing codes must be easy to read at a glance and stay on screen
         * while the keyboard waits for the user to enter them. */
        int x = MARGIN, y = 245, w = W - 2 * MARGIN, h = 300;
        rrect_fill(x, y, w, h, 22, 0xF0);
        rrect_line(x + 2, y + 2, w - 4, h - 4, 22, 4, BLACK);
        text_center(&f_ui_bold, 32, W / 2, y + 36, "TYPE THIS CODE ON YOUR KEYBOARD", BLACK);
        text_center(&f_ui_bold, 112, W / 2, y + 98, bt_pin, BLACK);
        text_center(&f_ui, 32, W / 2, y + 218, "Then press Enter on the keyboard", BLACK);
        text_center(&f_ui, 26, W / 2, y + 258, "Waiting for confirmation...", 0x60);

        /* Keep the passcode as the only action on this screen. The header's
         * Back button still works if the user needs to cancel pairing. */
        toggle_btn = scan_btn = (rect){0, 0, 0, 0};
        for (int i = 0; i < MAX_DEV; i++)
            p_act_btn[i] = p_forget_btn[i] = a_pair_btn[i] = (rect){0, 0, 0, 0};
        flip();
        return;
    }

    int bw = (W - 2 * MARGIN - 24) / 2;
    toggle_btn = (rect){MARGIN, 255, bw, 96};
    scan_btn = (rect){MARGIN + bw + 24, 255, bw, 96};
    pill(toggle_btn, enabled ? "Disable" : "Enable", enabled);
    pill(scan_btn, scanning ? "Scanning" : "Scan", scanning);

    int y = 395;
    text(&f_serif_bold, 48, MARGIN, y, "Paired Keyboards", BLACK);
    y += 68;
    if (npaired == 0) {
        text(&f_ui, 30, MARGIN, y, "No paired keyboards yet.", 0x60);
        y += 60;
    } else {
        for (int i = 0; i < npaired && y < 860; i++) {
            bt_dev *d = &paired[i];
            char label[140];
            snprintf(label, sizeof label, "%s%s", d->name, d->connected ? " (Connected)" : "");
            text_fit(&f_ui_bold, 32, label, W - 2 * MARGIN - 420, fit, sizeof fit);
            text(&f_ui_bold, 32, MARGIN, y + 10, fit, BLACK);
            text(&f_ui, 24, MARGIN, y + 52, d->addr, 0x60);
            p_act_btn[i] = (rect){W - MARGIN - 400, y + 6, 200, 76};
            p_forget_btn[i] = (rect){W - MARGIN - 180, y + 6, 180, 76};
            pill(p_act_btn[i], d->connected ? "Disconnect" : "Connect", d->connected);
            pill(p_forget_btn[i], "Forget", 0);
            fill(MARGIN, y + 98, W - 2 * MARGIN, 2, 0xD0);
            y += 112;
        }
    }

    y += 24;
    text(&f_serif_bold, 48, MARGIN, y, "Available Devices", BLACK);
    y += 68;
    if (!avail_hw) {
        text(&f_ui, 30, MARGIN, y, "Bluetooth controller or /dev/uhid unavailable.", 0x60);
    } else if (!enabled) {
        text(&f_ui, 30, MARGIN, y, "Enable Bluetooth and tap Scan to discover keyboards.", 0x60);
    } else if (navail == 0) {
        text(&f_ui, 30, MARGIN, y, scanning ? "Listening for advertisements..." : "Tap Scan to search for nearby keyboards.", 0x60);
    } else {
        for (int i = 0; i < navail && y < H - 120; i++) {
            bt_dev *d = &avail[i];
            text_fit(&f_ui_bold, 32, d->name, W - 2 * MARGIN - 220, fit, sizeof fit);
            text(&f_ui_bold, 32, MARGIN, y + 10, fit, BLACK);
            text(&f_ui, 24, MARGIN, y + 52, d->addr, 0x60);
            a_pair_btn[i] = (rect){W - MARGIN - 190, y + 6, 190, 76};
            pill(a_pair_btn[i], "Pair", 0);
            fill(MARGIN, y + 98, W - 2 * MARGIN, 2, 0xD0);
            y += 112;
        }
    }
    flip();
}

int main(void) {
    if (fb_open() || fonts_load()) return 1;
    input_open();
    if (ensure_service() == 0) refresh_status();
    else {
        snprintf(bt_state, sizeof bt_state, "unavailable");
        snprintf(bt_error, sizeof bt_error, "Service did not start; see linux/bt-hid.log");
    }
    draw();

    for (;;) {
        int scanning = strcmp(bt_state, "scanning") == 0;
        int starting = strcmp(bt_state, "starting") == 0;
        int connecting = strcmp(bt_state, "connecting") == 0;
        event e = input_wait(scanning || starting || connecting ? 1500 : -1);
        if (e.type == EV_POWER) return 0;
        if (e.type == EV_NONE) {
            refresh_status();
            draw();
            continue;
        }
        if (e.type == EV_DOWN) {
            if (hit(back_btn, e.x, e.y)) press_on(back_btn);
            else if (hit(toggle_btn, e.x, e.y)) press_on(toggle_btn);
            else if (hit(scan_btn, e.x, e.y)) press_on(scan_btn);
            else {
                for (int i = 0; i < npaired; i++) {
                    if (hit(p_act_btn[i], e.x, e.y)) press_on(p_act_btn[i]);
                    else if (hit(p_forget_btn[i], e.x, e.y)) press_on(p_forget_btn[i]);
                }
                for (int i = 0; i < navail; i++) {
                    if (hit(a_pair_btn[i], e.x, e.y)) press_on(a_pair_btn[i]);
                }
            }
            continue;
        }
        if (e.type != EV_TAP) continue;
        press_forget();
        if (hit(back_btn, e.x, e.y)) return 0;

        char resp[512], cmd[256];
        if (hit(toggle_btn, e.x, e.y)) {
            int enabled = strcmp(bt_state, "disabled") != 0 && strcmp(bt_state, "stopped") != 0;
            bt_cmd(enabled ? "DISABLE" : "ENABLE", resp, sizeof resp);
        } else if (hit(scan_btn, e.x, e.y)) {
            if (bt_cmd("SCAN", resp, sizeof resp) == 0 && !strncmp(resp, "ERR ", 4)) {
                toast(resp + 4);
                sleep(2);
            }
        } else {
            for (int i = 0; i < npaired; i++) {
                if (hit(p_act_btn[i], e.x, e.y)) {
                    snprintf(cmd, sizeof cmd, "%s %s %s", paired[i].connected ? "DISCONNECT" : "CONNECT", paired[i].addr, paired[i].protocol);
                    if (bt_cmd(cmd, resp, sizeof resp) == 0 && !strncmp(resp, "ERR ", 4)) {
                        toast(resp + 4);
                        sleep(2);
                    }
                    break;
                }
                if (hit(p_forget_btn[i], e.x, e.y)) {
                    snprintf(cmd, sizeof cmd, "FORGET %s", paired[i].addr);
                    if (bt_cmd(cmd, resp, sizeof resp) < 0) {
                        toast("Could not reach Bluetooth service");
                        sleep(2);
                    } else if (!strncmp(resp, "ERR ", 4)) {
                        toast(resp + 4);
                        sleep(2);
                    } else {
                        toast("Keyboard forgotten");
                        sleep(1);
                    }
                    break;
                }
            }
            for (int i = 0; i < navail; i++) {
                if (hit(a_pair_btn[i], e.x, e.y)) {
                    toast("Pairing...");
                    snprintf(cmd, sizeof cmd, "PAIR %s %s %s", avail[i].addr, avail[i].protocol, avail[i].name);
                    if (bt_cmd(cmd, resp, sizeof resp) == 0 && !strncmp(resp, "ERR ", 4)) {
                        toast(resp + 4);
                        sleep(2);
                    }
                    break;
                }
            }
        }
        refresh_status();
        draw();
    }
}
