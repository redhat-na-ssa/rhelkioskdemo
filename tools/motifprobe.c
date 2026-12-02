/*
 * motifprobe.c - a minimal real Motif (Xm/Xt) application for testing how
 * RHEL 10's Mutter treats legacy Motif programs running through Xwayland.
 *
 * It opens one XmMainWindow at a requested position and size, then every
 * second logs where the window really is (root coordinates of the client
 * area, read back from the X server), the screen size, and which display it
 * is connected to. Changes are logged as they happen, so it can be left
 * running to see whether the window moves, for example when an RDP client
 * connects to a headless session and the monitor layout changes.
 *
 * Build (RHEL 10: motif-devel comes from EPEL, libXt-devel from AppStream):
 *   gcc -O2 -Wall -o motifprobe motifprobe.c -lXm -lXt -lX11
 *
 * Run:
 *   ./motifprobe [--x N] [--y N] [--w N] [--h N] [--title T]
 *                [--nodecor] [--seconds N]
 *
 *   --nodecor   ask the WM for no decorations via XmNmwmDecorations
 *               (Motif's own _MOTIF_WM_HINTS path)
 *   --seconds   exit after N seconds (default: run until killed)
 *
 * Output lines (stdout, line-buffered):
 *   START display=:0 screen=1280x800 request=100,100 400x300
 *   POS t=1 client=101,137 size=400x300 screen=1280x800
 *   MOVED t=42 client=... (previous ...)
 */
#include <Xm/Xm.h>
#include <Xm/MainW.h>
#include <Xm/Label.h>
#include <Xm/MwmUtil.h>
#include <X11/Xlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Widget top;
static int tick, last_x = -99999, last_y = -99999, last_w, last_h;
static int last_sw, last_sh;
static int max_seconds;

static void sample(XtPointer data, XtIntervalId *id)
{
    (void)data; (void)id;
    Display *dpy = XtDisplay(top);
    Window win = XtWindow(top), child;
    int rx = 0, ry = 0;
    XWindowAttributes wa;

    tick++;
    XGetWindowAttributes(dpy, win, &wa);
    XTranslateCoordinates(dpy, win, DefaultRootWindow(dpy), 0, 0,
                          &rx, &ry, &child);
    int sw = DisplayWidth(dpy, DefaultScreen(dpy));
    int sh = DisplayHeight(dpy, DefaultScreen(dpy));

    if (rx != last_x || ry != last_y || wa.width != last_w ||
        wa.height != last_h || sw != last_sw || sh != last_sh) {
        if (last_x == -99999)
            printf("POS t=%d client=%d,%d size=%dx%d screen=%dx%d\n",
                   tick, rx, ry, wa.width, wa.height, sw, sh);
        else
            printf("MOVED t=%d client=%d,%d size=%dx%d screen=%dx%d "
                   "(previous %d,%d %dx%d screen=%dx%d)\n",
                   tick, rx, ry, wa.width, wa.height, sw, sh,
                   last_x, last_y, last_w, last_h, last_sw, last_sh);
        last_x = rx; last_y = ry; last_w = wa.width; last_h = wa.height;
        last_sw = sw; last_sh = sh;
    }
    if (max_seconds && tick >= max_seconds) {
        printf("END t=%d\n", tick);
        exit(0);
    }
    XtAppAddTimeOut(XtWidgetToApplicationContext(top), 1000, sample, NULL);
}

int main(int argc, char **argv)
{
    int x = 100, y = 100, w = 400, h = 300, nodecor = 0;
    const char *title = "motifprobe";
    XtAppContext app;

    setvbuf(stdout, NULL, _IOLBF, 0);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--x") && i + 1 < argc) x = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--y") && i + 1 < argc) y = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--w") && i + 1 < argc) w = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--h") && i + 1 < argc) h = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--title") && i + 1 < argc) title = argv[++i];
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc)
            max_seconds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--nodecor")) nodecor = 1;
        else {
            fprintf(stderr, "usage: %s [--x N] [--y N] [--w N] [--h N] "
                    "[--title T] [--nodecor] [--seconds N]\n", argv[0]);
            return 2;
        }
    }

    /* Pass argc=1 so Xt doesn't try to parse our own options. */
    int xt_argc = 1;
    top = XtVaOpenApplication(&app, "MotifProbe", NULL, 0, &xt_argc, argv,
                              NULL, applicationShellWidgetClass,
                              XmNx, x, XmNy, y, XmNwidth, w, XmNheight, h,
                              XmNtitle, title,
                              NULL);
    if (nodecor)
        XtVaSetValues(top, XmNmwmDecorations, 0, NULL);

    Widget mw = XmCreateMainWindow(top, "main", NULL, 0);
    char text[256];
    snprintf(text, sizeof text, "%s on %s", title,
             DisplayString(XtDisplay(top)));
    XmString s = XmStringCreateLocalized(text);
    Widget lbl = XtVaCreateManagedWidget("label", xmLabelWidgetClass, mw,
                                         XmNlabelString, s, NULL);
    XmStringFree(s);
    (void)lbl;
    XtManageChild(mw);
    XtRealizeWidget(top);

    printf("START display=%s screen=%dx%d request=%d,%d %dx%d title=%s%s\n",
           DisplayString(XtDisplay(top)),
           DisplayWidth(XtDisplay(top), 0), DisplayHeight(XtDisplay(top), 0),
           x, y, w, h, title, nodecor ? " nodecor" : "");
    XtAppAddTimeOut(app, 1000, sample, NULL);
    XtAppMainLoop(app);
    return 0;
}
