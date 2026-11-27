// Copyright 2026 Kestrel Browser Authors.
// Phase C.2 (macOS): NSWindowStyleMaskFullSizeContentView + traffic lights y=21px.

#import <AppKit/AppKit.h>

#include "base/auto_reset.h"
#include "base/mac/scoped_sending_event.h"
#include "base/message_loop/message_pump_apple.h"
#include "base/observer_list.h"
#include "chromium/kestrel_embedder/window_shell.h"
#include "content/public/browser/native_event_processor_mac.h"
#include "content/public/browser/native_event_processor_observer_mac.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"

@interface KestrelMenuTarget : NSObject
+ (instancetype)sharedTarget;
- (void)dispatchChromeItem:(NSMenuItem*)sender;
- (void)contextInspectElement:(NSMenuItem*)sender;
@end

@implementation KestrelMenuTarget {
  content::WebContents* _contextContents;
  int _inspectX;
  int _inspectY;
}

+ (instancetype)sharedTarget {
  static KestrelMenuTarget* target = [[KestrelMenuTarget alloc] init];
  return target;
}

- (void)setContextContents:(content::WebContents*)contents x:(int)x y:(int)y {
  _contextContents = contents;
  _inspectX = x;
  _inspectY = y;
}

- (void)dispatchChromeItem:(NSMenuItem*)sender {
  NSString* payload = [sender representedObject];
  if (payload) {
    kestrel::DispatchChromeActionForActiveWindow([payload UTF8String]);
  }
}

- (void)contextInspectElement:(NSMenuItem*)sender {
  if (_contextContents) {
    kestrel::InspectElementForWebContents(_contextContents, _inspectX,
                                          _inspectY);
  }
}

@end

namespace {

NSMenuItem* MakeChromeMenuItem(NSString* title,
                               NSString* payload,
                               NSString* key,
                               NSEventModifierFlags mask =
                                   NSEventModifierFlagCommand) {
  NSMenuItem* item =
      [[NSMenuItem alloc] initWithTitle:title
                                 action:@selector(dispatchChromeItem:)
                          keyEquivalent:key];
  [item setTarget:[KestrelMenuTarget sharedTarget]];
  [item setRepresentedObject:payload];
  if ([key length] > 0) {
    [item setKeyEquivalentModifierMask:mask];
  }
  return item;
}

void BuildMacOSMainMenu(NSApplication* app) {
  NSMenu* mainMenu = [[NSMenu alloc] init];

  // App menu (Kestrel)
  NSMenuItem* appItem = [[NSMenuItem alloc] init];
  NSMenu* appMenu = [[NSMenu alloc] initWithTitle:@"Kestrel"];
  [appMenu addItem:MakeChromeMenuItem(
                       @"About Kestrel",
                       @"{\"type\":\"open_internal\",\"page\":\"version\"}",
                       @"")];
  [appMenu addItem:MakeChromeMenuItem(
                       @"Settings...",
                       @"{\"type\":\"open_internal\",\"page\":\"settings\"}",
                       @",")];
  [appMenu addItem:[NSMenuItem separatorItem]];
  [appMenu addItemWithTitle:@"Quit Kestrel"
                     action:@selector(terminate:)
              keyEquivalent:@"q"];
  [appItem setSubmenu:appMenu];
  [mainMenu addItem:appItem];

  // File menu
  NSMenuItem* fileItem = [[NSMenuItem alloc] init];
  NSMenu* fileMenu = [[NSMenu alloc] initWithTitle:@"File"];
  [fileMenu addItem:MakeChromeMenuItem(@"New Tab", @"{\"type\":\"new_tab\"}",
                                       @"t")];
  [fileMenu addItem:MakeChromeMenuItem(@"New Window",
                                       @"{\"type\":\"new_window\"}", @"n")];
  [fileMenu
      addItem:MakeChromeMenuItem(@"New Incognito Window",
                                 @"{\"type\":\"new_incognito_window\"}", @"N",
                                 NSEventModifierFlagCommand |
                                     NSEventModifierFlagShift)];
  [fileMenu addItem:[NSMenuItem separatorItem]];
  [fileMenu addItem:MakeChromeMenuItem(@"Close Tab",
                                       @"{\"type\":\"close_current_tab\"}",
                                       @"w")];
  [fileMenu
      addItem:MakeChromeMenuItem(@"Close Window",
                                 @"{\"type\":\"close_window\"}", @"W",
                                 NSEventModifierFlagCommand |
                                     NSEventModifierFlagShift)];
  [fileItem setSubmenu:fileMenu];
  [mainMenu addItem:fileItem];

  // Edit menu (routes through responder chain for web content & omnibox)
  NSMenuItem* editItem = [[NSMenuItem alloc] init];
  NSMenu* editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];
  [editMenu addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
  NSMenuItem* redoItem =
      [[NSMenuItem alloc] initWithTitle:@"Redo"
                                 action:@selector(redo:)
                          keyEquivalent:@"Z"];
  [redoItem setKeyEquivalentModifierMask:NSEventModifierFlagCommand |
                                         NSEventModifierFlagShift];
  [editMenu addItem:redoItem];
  [editMenu addItem:[NSMenuItem separatorItem]];
  [editMenu addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
  [editMenu addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
  [editMenu addItemWithTitle:@"Paste"
                      action:@selector(paste:)
               keyEquivalent:@"v"];
  [editMenu addItemWithTitle:@"Select All"
                      action:@selector(selectAll:)
               keyEquivalent:@"a"];
  [editMenu addItem:[NSMenuItem separatorItem]];
  [editMenu addItem:MakeChromeMenuItem(@"Find...", @"{\"type\":\"find\"}",
                                       @"f")];
  [editItem setSubmenu:editMenu];
  [mainMenu addItem:editItem];

  // View menu
  NSMenuItem* viewItem = [[NSMenuItem alloc] init];
  NSMenu* viewMenu = [[NSMenu alloc] initWithTitle:@"View"];
  [viewMenu addItem:MakeChromeMenuItem(@"Back", @"{\"type\":\"back\"}", @"[")];
  [viewMenu addItem:MakeChromeMenuItem(@"Forward", @"{\"type\":\"forward\"}",
                                       @"]")];
  [viewMenu addItem:MakeChromeMenuItem(@"Reload This Page",
                                       @"{\"type\":\"reload\"}", @"r")];
  [viewMenu
      addItem:MakeChromeMenuItem(@"Force Reload",
                                 @"{\"type\":\"force_reload\"}", @"R",
                                 NSEventModifierFlagCommand |
                                     NSEventModifierFlagShift)];
  [viewMenu addItem:[NSMenuItem separatorItem]];
  [viewMenu addItem:MakeChromeMenuItem(@"Zoom In", @"{\"type\":\"zoom_in\"}",
                                       @"=")];
  [viewMenu addItem:MakeChromeMenuItem(@"Zoom Out", @"{\"type\":\"zoom_out\"}",
                                       @"-")];
  [viewMenu addItem:MakeChromeMenuItem(@"Actual Size",
                                       @"{\"type\":\"zoom_reset\"}", @"0")];
  [viewMenu addItem:[NSMenuItem separatorItem]];
  [viewMenu addItem:MakeChromeMenuItem(@"Focus Address Bar",
                                       @"{\"type\":\"focus_omnibox\"}", @"l")];
  [viewMenu addItem:MakeChromeMenuItem(@"Toggle Theme",
                                       @"{\"type\":\"toggle_theme\"}", @"")];
  [viewMenu
      addItem:MakeChromeMenuItem(@"Developer Tools / Inspect",
                                 @"{\"type\":\"open_devtools\"}", @"i",
                                 NSEventModifierFlagCommand |
                                     NSEventModifierFlagOption)];
  [viewItem setSubmenu:viewMenu];
  [mainMenu addItem:viewItem];

  // Bookmarks menu
  NSMenuItem* bmItem = [[NSMenuItem alloc] init];
  NSMenu* bmMenu = [[NSMenu alloc] initWithTitle:@"Bookmarks"];
  [bmMenu
      addItem:MakeChromeMenuItem(
                  @"Bookmark Manager",
                  @"{\"type\":\"open_internal\",\"page\":\"bookmarks\"}", @"b",
                  NSEventModifierFlagCommand | NSEventModifierFlagOption)];
  [bmMenu addItem:MakeChromeMenuItem(
                      @"Show History",
                      @"{\"type\":\"open_internal\",\"page\":\"history\"}",
                      @"y")];
  [bmMenu
      addItem:MakeChromeMenuItem(
                  @"Downloads",
                  @"{\"type\":\"open_internal\",\"page\":\"downloads\"}", @"j",
                  NSEventModifierFlagCommand | NSEventModifierFlagShift)];
  [bmItem setSubmenu:bmMenu];
  [mainMenu addItem:bmItem];

  // Help menu
  NSMenuItem* helpItem = [[NSMenuItem alloc] init];
  NSMenu* helpMenu = [[NSMenu alloc] initWithTitle:@"Help"];
  [helpMenu addItem:MakeChromeMenuItem(
                        @"Kestrel Version",
                        @"{\"type\":\"open_internal\",\"page\":\"version\"}",
                        @"")];
  [helpMenu addItem:MakeChromeMenuItem(
                        @"Settings",
                        @"{\"type\":\"open_internal\",\"page\":\"settings\"}",
                        @"")];
  [helpItem setSubmenu:helpMenu];
  [mainMenu addItem:helpItem];

  [app setMainMenu:mainMenu];
}

}  // namespace

@interface KestrelApplication
    : NSApplication <CrAppProtocol, CrAppControlProtocol, NativeEventProcessor>
- (BOOL)isHandlingSendEvent;
- (void)setHandlingSendEvent:(BOOL)handlingSendEvent;
@end

@implementation KestrelApplication {
  base::ObserverList<content::NativeEventProcessorObserver>::Unchecked
      _observers;
  BOOL _handlingSendEvent;
}

- (BOOL)isHandlingSendEvent {
  return _handlingSendEvent;
}

- (void)setHandlingSendEvent:(BOOL)handlingSendEvent {
  _handlingSendEvent = handlingSendEvent;
}

- (void)sendEvent:(NSEvent*)event {
  base::AutoReset<BOOL> scoper(&_handlingSendEvent, YES);
  content::ScopedNotifyNativeEventProcessorObserver scopedObserverNotifier(
      &_observers, event);
  [super sendEvent:event];
}

- (void)addNativeEventProcessorObserver:
    (content::NativeEventProcessorObserver*)observer {
  _observers.AddObserver(observer);
}

- (void)removeNativeEventProcessorObserver:
    (content::NativeEventProcessorObserver*)observer {
  _observers.RemoveObserver(observer);
}

@end

namespace kestrel {

void InitMacOSApplication() {
  NSApplication* app = [KestrelApplication sharedApplication];
  [app setActivationPolicy:NSApplicationActivationPolicyRegular];
  BuildMacOSMainMenu(app);
  [app activateIgnoringOtherApps:YES];
}

void ConfigureMacOSFramelessWindow(views::Widget* widget) {
  if (!widget) return;
  gfx::NativeWindow native_win = widget->GetNativeWindow();
  NSWindow* ns_win = native_win.GetNativeNSWindow();
  if (!ns_win) return;

  ns_win.styleMask |= NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                      NSWindowStyleMaskMiniaturizable |
                      NSWindowStyleMaskResizable |
                      NSWindowStyleMaskFullSizeContentView;
  ns_win.titlebarAppearsTransparent = YES;
  ns_win.titleVisibility = NSWindowTitleHidden;
  ns_win.movableByWindowBackground = NO;
  if (@available(macOS 11.0, *)) {
    ns_win.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
  }

  // Position native macOS traffic lights vertically centered at y = 21px
  // inside the 42px top tab strip.
  NSButton* close_btn = [ns_win standardWindowButton:NSWindowCloseButton];
  NSButton* min_btn = [ns_win standardWindowButton:NSWindowMiniaturizeButton];
  NSButton* zoom_btn = [ns_win standardWindowButton:NSWindowZoomButton];
  NSView* titlebar_container = close_btn ? close_btn.superview : nil;
  if (titlebar_container) {
    NSRect container_frame = titlebar_container.frame;
    const CGFloat target_center_y = container_frame.size.height - 21.0;
    for (NSButton* btn in @[ close_btn, min_btn, zoom_btn ]) {
      if (!btn) continue;
      [btn setEnabled:YES];
      NSRect f = btn.frame;
      f.origin.y = target_center_y - (f.size.height * 0.5);
      [btn setFrame:f];
    }
  }

  if (@available(macOS 14.0, *)) {
    [NSApp activate];
  } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
  }
  [ns_win makeKeyAndOrderFront:nil];
}

void SetMacOSWindowAppearance(views::Widget* widget, bool dark) {
  NSAppearance* appearance = [NSAppearance
      appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
  [NSApp setAppearance:appearance];
  if (!widget) return;
  NSWindow* ns_win = widget->GetNativeWindow().GetNativeNSWindow();
  if (!ns_win) return;
  [ns_win setAppearance:appearance];
}

void StartMacOSWindowDrag(views::Widget* widget) {
  if (!widget) return;
  NSWindow* ns_win = widget->GetNativeWindow().GetNativeNSWindow();
  if (!ns_win) return;
  NSEvent* ev = [NSApp currentEvent];
  if (ev && (ev.type == NSEventTypeLeftMouseDown ||
             ev.type == NSEventTypeLeftMouseDragged)) {
    [ns_win performWindowDragWithEvent:ev];
    return;
  }
  NSPoint screen_pt = [NSEvent mouseLocation];
  NSPoint win_pt = [ns_win convertPointFromScreen:screen_pt];
  NSEvent* drag_ev = [NSEvent
      mouseEventWithType:NSEventTypeLeftMouseDown
                location:win_pt
           modifierFlags:0
               timestamp:[[NSProcessInfo processInfo] systemUptime]
            windowNumber:[ns_win windowNumber]
                 context:nil
             eventNumber:0
              clickCount:1
                pressure:1.0];
  if (drag_ev) {
    [ns_win performWindowDragWithEvent:drag_ev];
  }
}

void ShowMacOSContextMenu(views::Widget* widget,
                          content::WebContents* contents,
                          int x,
                          int y,
                          bool can_go_back,
                          bool can_go_forward) {
  if (!widget || !contents) return;
  NSWindow* ns_win = widget->GetNativeWindow().GetNativeNSWindow();
  NSView* view = ns_win ? [ns_win contentView] : nil;
  if (!view) return;

  [[KestrelMenuTarget sharedTarget] setContextContents:contents x:x y:y];
  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Context"];
  [menu setAutoenablesItems:NO];

  NSMenuItem* backItem = MakeChromeMenuItem(@"Back", @"{\"type\":\"back\"}", @"");
  [backItem setEnabled:can_go_back];
  [menu addItem:backItem];

  NSMenuItem* fwdItem =
      MakeChromeMenuItem(@"Forward", @"{\"type\":\"forward\"}", @"");
  [fwdItem setEnabled:can_go_forward];
  [menu addItem:fwdItem];

  [menu addItem:MakeChromeMenuItem(@"Reload", @"{\"type\":\"reload\"}", @"")];
  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@""];
  [menu addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@""];
  [menu addItemWithTitle:@"Select All"
                  action:@selector(selectAll:)
           keyEquivalent:@""];
  [menu addItem:[NSMenuItem separatorItem]];

  NSMenuItem* inspectItem =
      [[NSMenuItem alloc] initWithTitle:@"Inspect Element"
                                 action:@selector(contextInspectElement:)
                          keyEquivalent:@""];
  [inspectItem setTarget:[KestrelMenuTarget sharedTarget]];
  [menu addItem:inspectItem];

  NSEvent* ev = [NSApp currentEvent];
  NSPoint pt = ev ? [ev locationInWindow] : [ns_win mouseLocationOutsideOfEventStream];
  [menu popUpMenuPositioningItem:nil atLocation:pt inView:view];
}

void ShowMacOSTabstripContextMenu(views::Widget* widget) {
  if (!widget) return;
  NSWindow* ns_win = widget->GetNativeWindow().GetNativeNSWindow();
  NSView* view = ns_win ? [ns_win contentView] : nil;
  if (!view) return;

  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Window"];
  [menu addItem:MakeChromeMenuItem(@"New Tab", @"{\"type\":\"new_tab\"}",
                                   @"")];
  [menu addItem:MakeChromeMenuItem(
                    @"Show History",
                    @"{\"type\":\"open_internal\",\"page\":\"history\"}", @"")];
  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItem:MakeChromeMenuItem(@"Minimize",
                                   @"{\"type\":\"minimize_window\"}", @"")];
  [menu addItem:MakeChromeMenuItem(@"Zoom / Maximize",
                                   @"{\"type\":\"maximize_window\"}", @"")];
  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItem:MakeChromeMenuItem(@"Close Window",
                                   @"{\"type\":\"close_window\"}", @"")];

  NSEvent* ev = [NSApp currentEvent];
  NSPoint pt =
      ev ? [ev locationInWindow] : [ns_win mouseLocationOutsideOfEventStream];
  [menu popUpMenuPositioningItem:nil atLocation:pt inView:view];
}

void ShowMacOSProfileMenu(views::Widget* widget,
                          int x,
                          int y,
                          const std::string& profiles_json) {
  if (!widget) return;
  NSWindow* ns_win = widget->GetNativeWindow().GetNativeNSWindow();
  NSView* view = ns_win ? [ns_win contentView] : nil;
  if (!view) return;

  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Profiles"];
  NSData* data = [NSData dataWithBytes:profiles_json.data()
                                length:profiles_json.size()];
  id parsed = data ? [NSJSONSerialization JSONObjectWithData:data
                                                     options:0
                                                       error:nil]
                   : nil;
  if ([parsed isKindOfClass:[NSArray class]]) {
    for (NSDictionary* prof in (NSArray*)parsed) {
      NSString* pid = prof[@"id"];
      NSString* pname = prof[@"name"];
      if (!pid || !pname) continue;
      NSString* title = [NSString stringWithFormat:@"Switch to %@", pname];
      NSString* payload = [NSString
          stringWithFormat:@"{\"type\":\"switch_profile\",\"profile_id\":\"%@\"}",
                           pid];
      [menu addItem:MakeChromeMenuItem(title, payload, @"")];
    }
    if ([(NSArray*)parsed count] > 0) {
      [menu addItem:[NSMenuItem separatorItem]];
    }
  }

  [menu addItem:MakeChromeMenuItem(@"New Incognito Window",
                                   @"{\"type\":\"new_incognito_window\"}",
                                   @"")];
  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItem:MakeChromeMenuItem(
                    @"History",
                    @"{\"type\":\"open_internal\",\"page\":\"history\"}", @"")];
  [menu addItem:MakeChromeMenuItem(
                    @"Bookmarks",
                    @"{\"type\":\"open_internal\",\"page\":\"bookmarks\"}",
                    @"")];
  [menu addItem:MakeChromeMenuItem(
                    @"Downloads",
                    @"{\"type\":\"open_internal\",\"page\":\"downloads\"}",
                    @"")];
  [menu addItem:MakeChromeMenuItem(
                    @"Settings",
                    @"{\"type\":\"open_internal\",\"page\":\"settings\"}",
                    @"")];
  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItem:MakeChromeMenuItem(@"Developer Tools / Inspect",
                                   @"{\"type\":\"open_devtools\"}", @"")];

  const CGFloat view_h = view.bounds.size.height;
  NSPoint pt = NSMakePoint(static_cast<CGFloat>(x) - 180.0,
                           view_h - static_cast<CGFloat>(y));
  [menu popUpMenuPositioningItem:nil atLocation:pt inView:view];
}

void ShowMacOSSiteInfoMenu(views::Widget* widget,
                           int x,
                           int y,
                           const std::string& url,
                           const std::string& cert_summary,
                           bool is_secure) {
  if (!widget) return;
  NSWindow* ns_win = widget->GetNativeWindow().GetNativeNSWindow();
  NSView* view = ns_win ? [ns_win contentView] : nil;
  if (!view) return;

  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Site Info"];
  [menu setAutoenablesItems:NO];

  NSString* statusTitle = @"Connection is not secure";
  if (url.rfind("kestrel://", 0) == 0) {
    statusTitle = @"Internal Kestrel Page";
  } else if (is_secure) {
    statusTitle = @"Connection is secure (HTTPS)";
  }
  NSMenuItem* statusItem = [[NSMenuItem alloc] initWithTitle:statusTitle
                                                      action:nil
                                               keyEquivalent:@""];
  [statusItem setEnabled:NO];
  [menu addItem:statusItem];

  NSString* urlStr = [NSString stringWithUTF8String:url.c_str()];
  NSMenuItem* urlItem = [[NSMenuItem alloc] initWithTitle:urlStr
                                                   action:nil
                                            keyEquivalent:@""];
  [urlItem setEnabled:NO];
  [menu addItem:urlItem];

  if (!cert_summary.empty()) {
    NSString* certStr = [NSString stringWithUTF8String:cert_summary.c_str()];
    NSMenuItem* certItem = [[NSMenuItem alloc] initWithTitle:certStr
                                                      action:nil
                                               keyEquivalent:@""];
    [certItem setEnabled:NO];
    [menu addItem:certItem];
  }

  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItem:MakeChromeMenuItem(
                    @"Site Settings & Permissions",
                    @"{\"type\":\"open_internal\",\"page\":\"settings\"}",
                    @"")];
  [menu addItem:MakeChromeMenuItem(@"Inspect Page / Security",
                                   @"{\"type\":\"open_devtools\"}", @"")];

  const CGFloat view_h = view.bounds.size.height;
  NSPoint pt =
      NSMakePoint(static_cast<CGFloat>(x), view_h - static_cast<CGFloat>(y));
  [menu popUpMenuPositioningItem:nil atLocation:pt inView:view];
}

void ExportPemWithMacOSDialog(views::Widget* widget,
                              const std::string& suggested_filename,
                              const std::string& pem_data) {
  if (pem_data.empty()) return;
  NSSavePanel* panel = [NSSavePanel savePanel];
  [panel setTitle:@"Export Certificate"];
  [panel setCanCreateDirectories:YES];
  [panel setExtensionHidden:NO];
  NSString* defaultName =
      [NSString stringWithUTF8String:suggested_filename.c_str()];
  if (!defaultName || [defaultName length] == 0) {
    defaultName = @"certificate.pem";
  }
  [panel setNameFieldStringValue:defaultName];

  NSWindow* parent =
      widget ? widget->GetNativeWindow().GetNativeNSWindow() : nil;
  auto write_pem = ^(NSModalResponse result) {
    if (result != NSModalResponseOK) return;
    NSURL* dest = [panel URL];
    if (!dest) return;
    NSString* content = [NSString stringWithUTF8String:pem_data.c_str()];
    if (content) {
      [content writeToURL:dest
               atomically:YES
                 encoding:NSUTF8StringEncoding
                    error:nil];
    }
  };
  if (parent) {
    [panel beginSheetModalForWindow:parent completionHandler:write_pem];
  } else {
    write_pem([panel runModal]);
  }
}

}  // namespace kestrel
