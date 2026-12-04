/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the window on Windows (host.h)
 *
 * Plain Win32 and GDI, nothing newer than Windows XP: one fixed-size
 * window, the pixels shown with SetDIBitsToDevice, the left button and
 * the keyboard read back.  The wait is MsgWaitForMultipleObjects over
 * the window's messages and an event per socket (WSAEventSelect); which
 * sockets are readable is then asked of select().  Without a window
 * the wait is host_none's.
 */
#include <winsock2.h>
#include <windows.h>
#include <string.h>
#include "host.h"
#include "host_none.h"

#define MAX_SOCKETS 16
#define CLASS_NAME  "MicroWAPPhone"

typedef struct {
    int    sock;                    /* SIM_NO_SOCKET: free */
    HANDLE event;
} sock_event_t;

static HWND                 g_window;
static int                  g_width;
static int                  g_height;
static const host_events_t *g_events;
static const uint32_t      *g_pixels;
static BITMAPINFO           g_bitmap;
static sock_event_t         g_sock_events[MAX_SOCKETS];

static void paint(HDC dc)
{
    if (!g_pixels)
        return;
    SetDIBitsToDevice(dc, 0, 0, (DWORD)g_width, (DWORD)g_height, 0, 0, 0,
                      (UINT)g_height, g_pixels, &g_bitmap, DIB_RGB_COLORS);
}

static void on_char(WPARAM code)
{
    if (code == '\b')
        g_events->key(HOST_KEY_BACKSPACE, 0);
    else if (code == '\r')
        g_events->key(HOST_KEY_ENTER, 0);
    else if (code >= 32 && code < 127)
        g_events->key(HOST_KEY_CHAR, (int)code);
}

static LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam)
{
    PAINTSTRUCT ps;

    switch (msg)
    {
    case WM_PAINT:
        paint(BeginPaint(window, &ps));
        EndPaint(window, &ps);
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(window);
        g_events->mouse((short)LOWORD(lparam), (short)HIWORD(lparam), 1);
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        g_events->mouse((short)LOWORD(lparam), (short)HIWORD(lparam), 0);
        return 0;
    case WM_CAPTURECHANGED:
    case WM_KILLFOCUS:
        /* The button's release may go elsewhere */
        g_events->mouse(-1, -1, 0);
        return 0;
    case WM_CHAR:
        on_char(wparam);
        return 0;
    case WM_KEYDOWN:
        if (wparam == VK_UP)
            g_events->key(HOST_KEY_UP, 0);
        else if (wparam == VK_DOWN)
            g_events->key(HOST_KEY_DOWN, 0);
        return 0;
    case WM_CLOSE:
        g_events->close();
        return 0;
    default:
        return DefWindowProcA(window, msg, wparam, lparam);
    }
}

int host_open(const char *title, int width, int height, const host_events_t *events)
{
    HINSTANCE instance = GetModuleHandleA(NULL);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    WNDCLASSA wc;
    RECT frame = { 0, 0, width, height };

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconA(instance, MAKEINTRESOURCEA(1));
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    wc.lpszClassName = CLASS_NAME;
    if (!RegisterClassA(&wc))
        return -1;

    g_width = width;
    g_height = height;
    g_events = events;
    memset(&g_bitmap, 0, sizeof(g_bitmap));
    g_bitmap.bmiHeader.biSize = sizeof(g_bitmap.bmiHeader);
    g_bitmap.bmiHeader.biWidth = width;
    g_bitmap.bmiHeader.biHeight = -height;     /* top row first */
    g_bitmap.bmiHeader.biPlanes = 1;
    g_bitmap.bmiHeader.biBitCount = 32;         /* 0x00RRGGBB: B, G, R, 0 in memory */
    g_bitmap.bmiHeader.biCompression = BI_RGB;
    for (int idx = 0; idx < MAX_SOCKETS; idx++)
        g_sock_events[idx].sock = -1;

    AdjustWindowRect(&frame, style, FALSE);
    g_window = CreateWindowA(CLASS_NAME, title, style, CW_USEDEFAULT, CW_USEDEFAULT,
                             frame.right - frame.left, frame.bottom - frame.top, NULL, NULL,
                             instance, NULL);
    if (!g_window)
        return -1;
    ShowWindow(g_window, SW_SHOWNORMAL);
    UpdateWindow(g_window);
    return 0;
}

void host_present(const uint32_t *pixels)
{
    HDC dc;

    g_pixels = pixels;
    if (!g_window)
        return;
    dc = GetDC(g_window);
    paint(dc);
    ReleaseDC(g_window, dc);
}

/* Every queued message: 1 if there were any */
static int drain(void)
{
    MSG msg;
    int any = 0;

    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
        any = 1;
    }
    return any;
}

static HANDLE event_for(int sock)
{
    sock_event_t *free_slot = NULL;

    for (int idx = 0; idx < MAX_SOCKETS; idx++)
    {
        if (g_sock_events[idx].sock == sock)
            return g_sock_events[idx].event;
        if (g_sock_events[idx].sock < 0 && !free_slot)
            free_slot = &g_sock_events[idx];
    }
    if (!free_slot)
        return NULL;
    free_slot->event = WSACreateEvent();
    if (free_slot->event == WSA_INVALID_EVENT)
        return NULL;
    free_slot->sock = sock;
    return free_slot->event;
}

void host_message(const char *title, const char *text)
{
    if (!g_window)
        return;
    MessageBoxA(g_window, text, title, MB_OK | MB_ICONINFORMATION);
}

void host_wait(const int *socks, int count, int timeout_ms, int *ready)
{
    HANDLE events[MAX_SOCKETS];
    int waiting = 0;

    if (!g_window)
    {
        host_none_wait(socks, count, timeout_ms, ready);
        return;
    }
    if (count > MAX_SOCKETS)
        count = MAX_SOCKETS;
    if (drain())
        timeout_ms = 0;
    if (host_none_wait(socks, count, 0, ready) || timeout_ms == 0)
        return;

    for (int idx = 0; idx < count; idx++)
    {
        HANDLE event = event_for(socks[idx]);
        if (!event)
            continue;
        WSAResetEvent(event);
        WSAEventSelect((SOCKET)socks[idx], event, FD_READ | FD_ACCEPT | FD_CLOSE);
        events[waiting++] = event;
    }
    MsgWaitForMultipleObjects((DWORD)waiting, events, FALSE,
                              timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms, QS_ALLINPUT);
    drain();
    host_none_wait(socks, count, 0, ready);
}

void host_forget_socket(int sock)
{
    for (int idx = 0; idx < MAX_SOCKETS; idx++)
    {
        if (g_sock_events[idx].sock != sock)
            continue;
        WSAEventSelect((SOCKET)sock, NULL, 0);
        WSACloseEvent(g_sock_events[idx].event);
        g_sock_events[idx].sock = -1;
    }
}
