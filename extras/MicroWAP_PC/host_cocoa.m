/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Nov-2026
 *
 * MicroWAP Browser PC simulator - the window on macOS (host.h)
 *
 * Plain Cocoa, macOS 11 and later: one fixed-size window whose view
 * draws the pixels as a CGImage (nearest neighbour, so a Retina screen
 * doubles them sharp), the left button and the keyboard read back.
 * The wait is nextEventMatchingMask: with a CFFileDescriptor per
 * socket on the run loop, whose callback posts an event to end it;
 * which sockets are readable is then asked of select().  Without a
 * window the wait is host_none's.
 */
#import <Cocoa/Cocoa.h>
#include <string.h>
#include "host.h"
#include "host_none.h"

#define MAX_SOCKETS 16

typedef struct {
    int                 sock;           /* -1: free */
    CFFileDescriptorRef watch;
    CFRunLoopSourceRef  source;
} sock_watch_t;

@interface PhoneView : NSView
@end

@interface PhoneDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@end

static NSWindow            *g_window;
static PhoneView           *g_view;
static PhoneDelegate       *g_delegate;
static CGColorSpaceRef      g_rgb;
static int                  g_width;
static int                  g_height;
static const host_events_t *g_events;
static const uint32_t      *g_pixels;
static sock_watch_t         g_watches[MAX_SOCKETS];

/* ---- The view: the pixels, the mouse and the keyboard ---- */
@implementation PhoneView

- (BOOL)acceptsFirstResponder
{
    return YES;
}

/* A click that brings the window forward presses the key under it too */
- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    return YES;
}

- (void)drawRect:(NSRect)dirty
{
    CGContextRef context = [[NSGraphicsContext currentContext] CGContext];
    size_t bytes = (size_t)g_width * (size_t)g_height * 4;
    CGDataProviderRef provider;
    CGImageRef image;

    if (!g_pixels || !context)
        return;
    /* 0x00RRGGBB words: B, G, R, 0 in memory */
    provider = CGDataProviderCreateWithData(NULL, g_pixels, bytes, NULL);
    image = CGImageCreate((size_t)g_width, (size_t)g_height, 8, 32, (size_t)g_width * 4, g_rgb,
                          kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, provider,
                          NULL, false, kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    if (!image)
        return;
    CGContextSetInterpolationQuality(context, kCGInterpolationNone);
    CGContextDrawImage(context, CGRectMake(0, 0, g_width, g_height), image);
    CGImageRelease(image);
}

/* The window's points, top-left origin */
- (void)report:(NSEvent *)event down:(int)down
{
    NSPoint at = [self convertPoint:[event locationInWindow] fromView:nil];

    g_events->mouse((int)at.x, g_height - 1 - (int)at.y, down);
}

- (void)mouseDown:(NSEvent *)event
{
    [self report:event down:1];
}

- (void)mouseUp:(NSEvent *)event
{
    [self report:event down:0];
}

- (void)keyDown:(NSEvent *)event
{
    NSString *chars = [event characters];

    /* Command keys are the menu's */
    if ([event modifierFlags] & NSEventModifierFlagCommand)
    {
        [super keyDown:event];
        return;
    }
    for (NSUInteger idx = 0; idx < [chars length]; idx++)
    {
        unichar code = [chars characterAtIndex:idx];
        if (code == NSUpArrowFunctionKey)
            g_events->key(HOST_KEY_UP, 0);
        else if (code == NSDownArrowFunctionKey)
            g_events->key(HOST_KEY_DOWN, 0);
        else if (code == NSDeleteCharacter || code == NSBackspaceCharacter)
            g_events->key(HOST_KEY_BACKSPACE, 0);
        else if (code == NSCarriageReturnCharacter || code == NSEnterCharacter)
            g_events->key(HOST_KEY_ENTER, 0);
        else if (code >= 32 && code < 127)
            g_events->key(HOST_KEY_CHAR, (int)code);
    }
}

@end

/* ---- The window and the application: closing is the simulator's ---- */
@implementation PhoneDelegate

- (BOOL)windowShouldClose:(NSWindow *)window
{
    g_events->close();
    return NO;
}

/* The button's release may go elsewhere */
- (void)windowDidResignKey:(NSNotification *)note
{
    g_events->mouse(-1, -1, 0);
}

/* Quit (Command-Q, the Dock, a logout): Cocoa ends the process (exit(0))
 * as soon as this returns; the simulator keeps nothing that would need
 * its own quit first.  Cancelling to quit later would abort a logout. */
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app
{
    g_events->close();
    return NSTerminateNow;
}

@end

/* The application menu: Hide and Quit */
static void build_menu(const char *title)
{
    NSString *name = [NSString stringWithUTF8String:title];
    NSMenu *bar = [[NSMenu alloc] initWithTitle:@""];
    NSMenuItem *top = [[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""];
    NSMenu *menu = [[NSMenu alloc] initWithTitle:name];

    [menu addItemWithTitle:[@"Hide " stringByAppendingString:name]
                    action:@selector(hide:) keyEquivalent:@"h"];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:[@"Quit " stringByAppendingString:name]
                    action:@selector(terminate:) keyEquivalent:@"q"];
    [top setSubmenu:menu];
    [bar addItem:top];
    [NSApp setMainMenu:bar];
}

int host_open(const char *title, int width, int height, const host_events_t *events)
{
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                              NSWindowStyleMaskMiniaturizable;

    @autoreleasepool
    {
        [NSApplication sharedApplication];
        if (![[NSScreen screens] count])
            return -1;              /* no window server (an ssh session) */
        g_width = width;
        g_height = height;
        g_events = events;
        g_rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        for (int idx = 0; idx < MAX_SOCKETS; idx++)
            g_watches[idx].sock = -1;

        /* A bare binary (not the .app) gets a Dock icon and a menu too */
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        g_delegate = [[PhoneDelegate alloc] init];
        [NSApp setDelegate:g_delegate];
        build_menu(title);
        [NSApp finishLaunching];

        g_window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, width, height)
                                               styleMask:style
                                                 backing:NSBackingStoreBuffered
                                                   defer:NO];
        if (!g_window)
            return -1;
        [g_window setReleasedWhenClosed:NO];
        [g_window setTitle:[NSString stringWithUTF8String:title]];
        [g_window setDelegate:g_delegate];
        g_view = [[PhoneView alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
        [g_window setContentView:g_view];
        [g_window makeFirstResponder:g_view];
        [g_window center];
        [g_window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
    }
    return 0;
}

void host_present(const uint32_t *pixels)
{
    g_pixels = pixels;
    if (!g_view)
        return;
    @autoreleasepool
    {
        [g_view setNeedsDisplay:YES];
        [g_view displayIfNeeded];
    }
}

void host_message(const char *title, const char *text)
{
    if (!g_window)
        return;
    @autoreleasepool
    {
        NSAlert *alert = [[NSAlert alloc] init];
        NSString *body = [NSString stringWithUTF8String:text];

        [alert setMessageText:[NSString stringWithUTF8String:title]];
        [alert setInformativeText:body ? body : @""];
        [alert addButtonWithTitle:@"OK"];
        [alert runModal];
        /* the button's release went to the alert */
        g_events->mouse(-1, -1, 0);
    }
}

/* ---- The wait ---- */
/* An event that only ends nextEventMatchingMask: (a socket's) */
static void post_wake(void)
{
    NSEvent *wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                       location:NSZeroPoint
                                  modifierFlags:0
                                      timestamp:0
                                   windowNumber:0
                                        context:nil
                                        subtype:0
                                          data1:0
                                          data2:0];

    [NSApp postEvent:wake atStart:NO];
}

static void on_socket(CFFileDescriptorRef watch, CFOptionFlags flags, void *info)
{
    (void)watch;
    (void)flags;
    (void)info;
    post_wake();
}

static sock_watch_t *watch_for(int sock)
{
    sock_watch_t *free_slot = NULL;

    for (int idx = 0; idx < MAX_SOCKETS; idx++)
    {
        if (g_watches[idx].sock == sock)
            return &g_watches[idx];
        if (g_watches[idx].sock < 0 && !free_slot)
            free_slot = &g_watches[idx];
    }
    if (!free_slot)
        return NULL;
    /* the socket stays open when the watch goes (sim_socket_close's) */
    free_slot->watch = CFFileDescriptorCreate(kCFAllocatorDefault, sock, false, on_socket, NULL);
    if (!free_slot->watch)
        return NULL;
    free_slot->source = CFFileDescriptorCreateRunLoopSource(kCFAllocatorDefault,
                                                            free_slot->watch, 0);
    if (!free_slot->source)
    {
        CFRelease(free_slot->watch);
        return NULL;
    }
    /* common modes: a socket also wakes a window drag's or a menu's loop */
    CFRunLoopAddSource(CFRunLoopGetMain(), free_slot->source, kCFRunLoopCommonModes);
    free_slot->sock = sock;
    return free_slot;
}

/* Every queued event: 1 if there were any (a wake is none) */
static int drain(void)
{
    NSEvent *event;
    int any = 0;

    while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                       untilDate:[NSDate distantPast]
                                          inMode:NSDefaultRunLoopMode
                                         dequeue:YES]) != nil)
    {
        if ([event type] == NSEventTypeApplicationDefined)
            continue;
        [NSApp sendEvent:event];
        any = 1;
    }
    [NSApp updateWindows];
    return any;
}

void host_wait(const int *socks, int count, int timeout_ms, int *ready)
{
    if (!g_window)
    {
        host_none_wait(socks, count, timeout_ms, ready);
        return;
    }
    if (count > MAX_SOCKETS)
        count = MAX_SOCKETS;
    @autoreleasepool
    {
        NSDate *until;
        NSEvent *event;

        if (drain())
            timeout_ms = 0;
        if (host_none_wait(socks, count, 0, ready) || timeout_ms == 0)
            return;

        for (int idx = 0; idx < count; idx++)
        {
            sock_watch_t *slot = watch_for(socks[idx]);
            if (slot)
                CFFileDescriptorEnableCallBacks(slot->watch, kCFFileDescriptorReadCallBack);
        }
        if (timeout_ms < 0)
            until = [NSDate distantFuture];
        else
            until = [NSDate dateWithTimeIntervalSinceNow:timeout_ms / 1000.0];
        event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                   untilDate:until
                                      inMode:NSDefaultRunLoopMode
                                     dequeue:YES];
        if (event && [event type] != NSEventTypeApplicationDefined)
            [NSApp sendEvent:event];
        drain();
        host_none_wait(socks, count, 0, ready);
    }
}

void host_forget_socket(int sock)
{
    if (!g_window)
        return;                     /* no window: no watches were made */
    for (int idx = 0; idx < MAX_SOCKETS; idx++)
    {
        sock_watch_t *slot = &g_watches[idx];
        if (slot->sock != sock)
            continue;
        CFRunLoopRemoveSource(CFRunLoopGetMain(), slot->source, kCFRunLoopCommonModes);
        CFRunLoopSourceInvalidate(slot->source);
        CFRelease(slot->source);
        CFFileDescriptorInvalidate(slot->watch);
        CFRelease(slot->watch);
        slot->sock = -1;
    }
}
