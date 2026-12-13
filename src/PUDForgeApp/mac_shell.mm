// The Cocoa half of the macOS shell (mac_shell.h), after StarDraft's mac_menus.mm and mac_window.mm. Built without
// ARC (CMake's default for .mm files): what is kept is retained by hand, the rest is autoreleased.

#import <Cocoa/Cocoa.h>

#include <SDL3/SDL.h>

#include "mac_shell.h"

namespace {

void (*gPick)(int) = nullptr;
std::vector<pfmac::MenuItem> (*gRefresh)(int) = nullptr;
int gOpen = 0;                    // the menus that are open now (menuWillOpen, menuDidClose)
int gPopupPick = -1;              // the item that the open context menu's pick gave
NSInteger gPopupHighlight = -1;   // the context menu's highlighted item (its tag)
bool gPopupOpen = false;
pfmac::MenuTexts gTexts;          // (the Window menu is made again from them each time it opens)

NSString* nsText(const std::string& s) {
    NSString* t = [NSString stringWithUTF8String:s.c_str()];
    return t ? t : @"";
}

NSEventModifierFlags maskOf(unsigned mods) {
    NSEventModifierFlags m = 0;
    if (mods & pfmac::kCmd) m |= NSEventModifierFlagCommand;
    if (mods & pfmac::kShift) m |= NSEventModifierFlagShift;
    if (mods & pfmac::kOption) m |= NSEventModifierFlagOption;
    if (mods & pfmac::kControl) m |= NSEventModifierFlagControl;
    return m;
}

NSWindow* cocoaWindow(SDL_Window* w) {
    if (!w) return nil;
    return (NSWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
}

}  // namespace

// The items' target: a pick of the menu bar goes to the program; a context menu's pick is kept for popupMenu.
@interface PUDForgeMenuTarget : NSObject
- (void)pick:(id)sender;
- (void)popupPick:(id)sender;
@end

// Counts the open menus, and makes a menu's items again as it opens (refreshIndex: refresh's menu; NSIntegerMin:
// none). The program's menus (keysOff) are not searched for key equivalents: their keys go to the window, where the
// view with the focus gets them first.
@interface PUDForgeMenuDelegate : NSObject <NSMenuDelegate>
@property(nonatomic) BOOL keysOff;
@property(nonatomic) BOOL popup;
@property(nonatomic) NSInteger refreshIndex;
@end

namespace {
PUDForgeMenuTarget* gTarget = nil;           // (kept for the program's life: a menu item does not keep its target)
PUDForgeMenuDelegate* gSubDelegate = nil;    // the submenus'
PUDForgeMenuDelegate* gKeysOn = nil;         // the application menu's
PUDForgeMenuDelegate* gPopupDelegate = nil;
NSMutableArray* gDelegates = nil;            // the menu bar's menus' (a menu does not keep its delegate)
NSMutableArray* gOldDelegates = nil;         // the menu bar before it (kept one more round)

// A pick that a key made, of an item of the program's menus (keysOff: the window runs their keys). macOS may still
// match a key to an item (Cmd+Z to Edit > Undo): that pick does nothing, or the command would run twice.
bool keyOfWindowMenu(id sender) {
    if ([[NSApp currentEvent] type] != NSEventTypeKeyDown || ![sender isKindOfClass:[NSMenuItem class]]) return false;
    id d = [[sender menu] delegate];
    return [d isKindOfClass:[PUDForgeMenuDelegate class]] && ((PUDForgeMenuDelegate*)d).keysOff;
}

void fillMenu(NSMenu* m, const std::vector<pfmac::MenuItem>& items, SEL act);
void fillWindowMenu(NSMenu* m);
}  // namespace

@implementation PUDForgeMenuTarget
- (void)pick:(id)sender {
    if (keyOfWindowMenu(sender)) return;
    if (gPick) gPick(int([sender tag]));
}
- (void)popupPick:(id)sender {
    gPopupPick = int([sender tag]);
}
@end

@implementation PUDForgeMenuDelegate
- (instancetype)init {
    if ((self = [super init])) _refreshIndex = NSIntegerMin;
    return self;
}
- (void)menuWillOpen:(NSMenu*)menu {
    (void)menu;
    ++gOpen;
}
- (void)menuDidClose:(NSMenu*)menu {
    (void)menu;
    if (gOpen > 0) --gOpen;
}
- (void)menuNeedsUpdate:(NSMenu*)menu {
    if (self.refreshIndex == NSIntegerMin || !gRefresh) return;
    if (self.refreshIndex >= 0) {
        const std::vector<pfmac::MenuItem> items = gRefresh(int(self.refreshIndex));
        [menu removeAllItems];
        fillMenu(menu, items, @selector(pick:));
    } else {
        fillWindowMenu(menu);
    }
}
- (BOOL)menuHasKeyEquivalent:(NSMenu*)menu forEvent:(NSEvent*)event target:(id*)target action:(SEL*)action {
    (void)menu, (void)event, (void)target, (void)action;
    return !self.keysOff;
}
- (void)menu:(NSMenu*)menu willHighlightItem:(NSMenuItem*)item {
    (void)menu;
    if (self.popup) gPopupHighlight = item && [item isEnabled] && ![item hasSubmenu] ? [item tag] : -1;
}
@end

namespace {

void makeObjects() {
    if (gTarget) return;
    [NSApplication sharedApplication];
    gTarget = [[PUDForgeMenuTarget alloc] init];
    gSubDelegate = [[PUDForgeMenuDelegate alloc] init];
    gSubDelegate.keysOff = YES;
    gKeysOn = [[PUDForgeMenuDelegate alloc] init];
    gPopupDelegate = [[PUDForgeMenuDelegate alloc] init];
    gPopupDelegate.popup = YES;
}

// The items into `m` (`act`: their action; a submenu's items have the submenus' delegate).
void fillMenu(NSMenu* m, const std::vector<pfmac::MenuItem>& items, SEL act) {
    for (const pfmac::MenuItem& it : items) {
        if (it.separator) {
            [m addItem:[NSMenuItem separatorItem]];
            continue;
        }
        NSMenuItem* mi = [[[NSMenuItem alloc] initWithTitle:nsText(it.title) action:nullptr keyEquivalent:@""] autorelease];
        if (!it.sub.empty()) {
            NSMenu* sub = [[[NSMenu alloc] initWithTitle:nsText(it.title)] autorelease];
            [sub setAutoenablesItems:NO];
            [sub setDelegate:act == @selector(pick:) ? gSubDelegate : gPopupDelegate];
            fillMenu(sub, it.sub, act);
            [mi setSubmenu:sub];
        } else {
            [mi setTarget:gTarget];
            [mi setAction:act];
            [mi setTag:it.tag];
            if (!it.key.empty()) {
                [mi setKeyEquivalent:nsText(it.key)];
                [mi setKeyEquivalentModifierMask:maskOf(it.mods)];
            }
            [mi setState:it.checked ? NSControlStateValueOn : NSControlStateValueOff];
        }
        [mi setEnabled:it.enabled ? YES : NO];
        [m addItem:mi];
    }
}

// An item that the system runs (target nil: the application or the key window).
NSMenuItem* systemItem(NSMenu* to, const std::string& title, SEL action, NSString* key, NSEventModifierFlags mask) {
    NSMenuItem* mi = [[[NSMenuItem alloc] initWithTitle:nsText(title) action:action keyEquivalent:key] autorelease];
    [mi setKeyEquivalentModifierMask:mask];
    [to addItem:mi];
    return mi;
}
// An item that the program runs.
NSMenuItem* programItem(NSMenu* to, const std::string& title, int tag, NSString* key, NSEventModifierFlags mask) {
    NSMenuItem* mi = systemItem(to, title, @selector(pick:), key, mask);
    [mi setTarget:gTarget];
    [mi setTag:tag];
    return mi;
}

// The Window menu: Minimize, Zoom, the open maps (refresh(-1)), Bring All to Front.
void fillWindowMenu(NSMenu* m) {
    [m removeAllItems];
    systemItem(m, gTexts.minimize, @selector(performMiniaturize:), @"m", NSEventModifierFlagCommand);
    systemItem(m, gTexts.zoom, @selector(performZoom:), @"", 0);
    if (gRefresh) {
        const std::vector<pfmac::MenuItem> maps = gRefresh(-1);
        if (!maps.empty()) {
            [m addItem:[NSMenuItem separatorItem]];
            for (const pfmac::MenuItem& it : maps)
                [programItem(m, it.title, it.tag, @"", 0) setState:it.checked ? NSControlStateValueOn : NSControlStateValueOff];
        }
    }
    [m addItem:[NSMenuItem separatorItem]];
    systemItem(m, gTexts.bringAll, @selector(arrangeInFront:), @"", 0);
}

void addMenu(NSMenu* bar, NSMenu* menu) {
    NSMenuItem* top = [[[NSMenuItem alloc] initWithTitle:[menu title] action:nullptr keyEquivalent:@""] autorelease];
    [top setSubmenu:menu];
    [bar addItem:top];
}

PUDForgeMenuDelegate* keptDelegate(BOOL keysOff, NSInteger refreshIndex) {
    PUDForgeMenuDelegate* d = [[[PUDForgeMenuDelegate alloc] init] autorelease];
    d.keysOff = keysOff;
    d.refreshIndex = refreshIndex;
    [gDelegates addObject:d];
    return d;
}

// After a context menu: a mouse button that went up while the menu had the mouse is up for SDL too (the menu took its
// event), so a view does not go on as if it were still held.
void releaseHeldButtons() {
    const SDL_MouseButtonFlags held = SDL_GetMouseState(nullptr, nullptr);
    const NSUInteger pressed = [NSEvent pressedMouseButtons];
    NSWindow* win = [NSApp keyWindow] ? [NSApp keyWindow] : [NSApp mainWindow];
    if (!win || !held) return;
    const NSPoint at = [win mouseLocationOutsideOfEventStream];
    struct Button {
        SDL_MouseButtonFlags sdl;
        NSUInteger ns;
        NSEventType up;
    };
    const Button buttons[] = {{SDL_BUTTON_LMASK, 1, NSEventTypeLeftMouseUp}, {SDL_BUTTON_RMASK, 2, NSEventTypeRightMouseUp}};
    for (const Button& b : buttons) {
        if (!(held & b.sdl) || (pressed & b.ns)) continue;
        NSEvent* e = [NSEvent mouseEventWithType:b.up location:at modifierFlags:0 timestamp:[[NSProcessInfo processInfo] systemUptime]
                                    windowNumber:[win windowNumber] context:nil eventNumber:0 clickCount:1 pressure:0];
        if (e) [NSApp postEvent:e atStart:NO];
    }
}

}  // namespace

namespace pfmac {

bool setMenuBar(const MenuTexts& t, int aboutTag, int settingsTag, const std::vector<std::string>& menus,
                std::vector<MenuItem> (*refresh)(int menu), void (*pick)(int tag)) {
    @autoreleasepool {
        makeObjects();
        if (gOpen > 0 || gPopupOpen) return false;
        gPick = pick, gRefresh = refresh, gTexts = t;
        [gOldDelegates release];
        gOldDelegates = gDelegates;
        gDelegates = [[NSMutableArray alloc] init];

        NSMenu* bar = [[[NSMenu alloc] initWithTitle:@""] autorelease];

        NSMenu* app = [[[NSMenu alloc] initWithTitle:nsText(t.app)] autorelease];
        [app setAutoenablesItems:NO];
        [app setDelegate:gKeysOn];
        programItem(app, t.about, aboutTag, @"", 0);
        [app addItem:[NSMenuItem separatorItem]];
        programItem(app, t.settings, settingsTag, @",", NSEventModifierFlagCommand);
        [app addItem:[NSMenuItem separatorItem]];
        NSMenuItem* services = systemItem(app, t.services, nullptr, @"", 0);
        NSMenu* servicesMenu = [[[NSMenu alloc] initWithTitle:nsText(t.services)] autorelease];
        [services setSubmenu:servicesMenu];
        [NSApp setServicesMenu:servicesMenu];
        [app addItem:[NSMenuItem separatorItem]];
        systemItem(app, t.hide, @selector(hide:), @"h", NSEventModifierFlagCommand);
        systemItem(app, t.hideOthers, @selector(hideOtherApplications:), @"h", NSEventModifierFlagCommand | NSEventModifierFlagOption);
        systemItem(app, t.showAll, @selector(unhideAllApplications:), @"", 0);
        [app addItem:[NSMenuItem separatorItem]];
        // (SDL's application turns terminate: into its quit event: the program asks about unsaved maps first)
        systemItem(app, t.quit, @selector(terminate:), @"q", NSEventModifierFlagCommand);
        addMenu(bar, app);

        for (size_t i = 0; i < menus.size(); ++i) {
            NSMenu* m = [[[NSMenu alloc] initWithTitle:nsText(menus[i])] autorelease];
            [m setAutoenablesItems:NO];
            [m setDelegate:keptDelegate(YES, NSInteger(i))];
            if (refresh) fillMenu(m, refresh(int(i)), @selector(pick:));
            addMenu(bar, m);
        }

        NSMenu* win = [[[NSMenu alloc] initWithTitle:nsText(t.window)] autorelease];
        [win setAutoenablesItems:NO];
        [win setDelegate:keptDelegate(NO, -1)];
        fillWindowMenu(win);
        // (not NSApp's windowsMenu: macOS would add the program's windows to it, beside the maps it lists)
        addMenu(bar, win);

        [NSApp setMainMenu:bar];
        return true;
    }
}

bool menuOpen() { return gOpen > 0 || gPopupOpen; }

bool dialogOpen() {
    @autoreleasepool {
        if ([NSApp modalWindow]) return true;
        for (NSWindow* w in [NSApp windows])
            if ([w attachedSheet]) return true;
        return false;
    }
}

int popupMenu(const std::vector<MenuItem>& items) {
    @autoreleasepool {
        makeObjects();
        if (gPopupOpen) return -1;
        NSMenu* m = [[[NSMenu alloc] initWithTitle:@""] autorelease];
        [m setAutoenablesItems:NO];
        [m setDelegate:gPopupDelegate];
        fillMenu(m, items, @selector(popupPick:));
        gPopupPick = -1, gPopupHighlight = -1, gPopupOpen = true;
        const BOOL picked = [m popUpMenuPositioningItem:nil atLocation:[NSEvent mouseLocation] inView:nil];
        gPopupOpen = false;
        releaseHeldButtons();
        if (gPopupPick >= 0) return gPopupPick;
        return picked ? int(gPopupHighlight) : -1;
    }
}

void setupWindow(SDL_Window* w) {
    @autoreleasepool {
        NSWindow* nw = cocoaWindow(w);
        if (!nw) return;
        // The green button: full screen in a space of its own, and Split View with another app's window.
        NSWindowCollectionBehavior b = [nw collectionBehavior];
        b &= ~(NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorFullScreenNone);
        b |= NSWindowCollectionBehaviorFullScreenPrimary | NSWindowCollectionBehaviorManaged;
        [nw setCollectionBehavior:b];
        [nw setTabbingMode:NSWindowTabbingModeDisallowed];  // (the program has its own map tabs: no system tab bar)
    }
}

void setWindowDocument(SDL_Window* w, const std::string& path, bool edited) {
    @autoreleasepool {
        NSWindow* nw = cocoaWindow(w);
        if (!nw) return;
        NSURL* url = path.empty() ? nil : [NSURL fileURLWithPath:nsText(path)];
        NSURL* had = [nw representedURL];
        if (!(url == nil && had == nil) && ![had isEqual:url]) [nw setRepresentedURL:url];
        if ([nw isDocumentEdited] != (edited ? YES : NO)) [nw setDocumentEdited:edited ? YES : NO];
    }
}

}  // namespace pfmac
