// Cilpa (alpha) for Mac: the VST3 plug-in's window, the page in a WKWebView inside the music app's view.
// The Audio Unit has its own window code, in src/CilpaAU.mm. Class names differ, because one app can load both.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include "../src/UiLink.h"

// The page never takes the keyboard, so playing notes on the computer keyboard keeps working in the music app.
@interface CilpaVst3Web_v1 : WKWebView
@end
@implementation CilpaVst3Web_v1
- (BOOL)acceptsFirstResponder { return NO; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
@end

@interface CilpaVst3Page_v1 : NSView <WKNavigationDelegate>
- (instancetype)initWithSize:(NSSize)size host:(cilpa::UiHost*)host;
- (void)show:(NSSize)size;
- (void)message:(NSString*)text;
- (void)close; // the host may be gone after this
@end

@interface CilpaVst3Messages_v1 : NSObject <WKScriptMessageHandler>
@property(weak) CilpaVst3Page_v1* target; // weak, because the web view keeps this object
@end
@implementation CilpaVst3Messages_v1
- (void)userContentController:(WKUserContentController*)c didReceiveScriptMessage:(WKScriptMessage*)m { if ([m.body isKindOfClass:[NSString class]]) [self.target message:m.body]; }
@end

@implementation CilpaVst3Page_v1 {
    cilpa::UiHost* _host; CilpaVst3Web_v1* _web; NSTimer* _timer; BOOL _ready; BOOL _busy;
}
- (instancetype)initWithSize:(NSSize)size host:(cilpa::UiHost*)host {
    if (!(self = [super initWithFrame:NSMakeRect(0, 0, size.width, size.height)])) return nil;
    _host = host; self.wantsLayer = YES; self.layer.backgroundColor = NSColor.blackColor.CGColor;
    CilpaVst3Messages_v1* messages = [CilpaVst3Messages_v1 new]; messages.target = self;
    WKWebViewConfiguration* cfg = [WKWebViewConfiguration new];
    cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [cfg.userContentController addScriptMessageHandler:messages name:@"host"];
    _web = [[CilpaVst3Web_v1 alloc] initWithFrame:self.bounds configuration:cfg]; _web.navigationDelegate = self;
    if (@available(macOS 12.0, *)) _web.underPageBackgroundColor = NSColor.blackColor;
    [self addSubview:_web]; [self show:size]; [self load];
    return self;
}
- (void)load {
    _ready = NO; _busy = NO;
    NSURL* url = [[NSBundle bundleForClass:[self class]] URLForResource:@"index" withExtension:@"html"];
    NSString* html = url ? [NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:nil] : nil;
    if (html) [_web loadHTMLString:html baseURL:nil];
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)w { if (_host) [self load]; }
- (void)show:(NSSize)size {
    [self setFrameSize:size]; _web.frame = self.bounds;
    _web.pageZoom = std::min(size.width / cilpa::kUiWidth, size.height / cilpa::kUiHeight);
}
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    [_timer invalidate]; _timer = nil;
    if (!self.window || !_host) return;
    __weak CilpaVst3Page_v1* weak = self;
    _timer = [NSTimer timerWithTimeInterval:1 / 60.0 repeats:YES block:^(NSTimer* t) { CilpaVst3Page_v1* s = weak; if (s) [s tick]; else [t invalidate]; }];
    _timer.tolerance = .002;
    [[NSRunLoop mainRunLoop] addTimer:_timer forMode:NSRunLoopCommonModes];
}
- (void)tick {
    if (!_host || !_ready || _busy) return;
    _busy = YES;
    __weak CilpaVst3Page_v1* weak = self;
    [_web evaluateJavaScript:@(cilpa::updateScript(*_host).c_str()) completionHandler:^(id, NSError*) { CilpaVst3Page_v1* s = weak; if (s) s->_busy = NO; }];
}
- (void)message:(NSString*)text {
    if (!_host) return;
    const char* utf8 = text.UTF8String; if (!utf8) return;
    const std::string kind = cilpa::receive(utf8, *_host);
    if (kind == "ready") { [_web evaluateJavaScript:@(cilpa::initScript().c_str()) completionHandler:nil]; _ready = YES; }
    else if (kind == "update") [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@CILPA_DOWNLOAD_URL]];
}
- (void)close {
    _host = nullptr; [_timer invalidate]; _timer = nil;
    [_web.configuration.userContentController removeScriptMessageHandlerForName:@"host"];
    _web.navigationDelegate = nil; [_web stopLoading]; [self removeFromSuperview];
}
@end

namespace cilpa {
namespace {

class Window final : public WebWindow {
public:
    explicit Window(CilpaVst3Page_v1* page) : page_(page) {}
    ~Window() override { @autoreleasepool { [page_ close]; page_ = nil; } }
    void resize(int w, int h) override { [page_ show:NSMakeSize(w, h)]; }
private:
    CilpaVst3Page_v1* page_;
};

} // namespace

WebWindow* WebWindow::create(void* parent, int width, int height, UiHost& host, void*) {
    @autoreleasepool {
        NSView* into = (__bridge NSView*)parent;
        CilpaVst3Page_v1* page = [[CilpaVst3Page_v1 alloc] initWithSize:NSMakeSize(width, height) host:&host]; if (!page) return nullptr;
        [into addSubview:page]; return new Window(page);
    }
}

} // namespace cilpa
