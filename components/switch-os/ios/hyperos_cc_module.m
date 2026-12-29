/* SPDX-License-Identifier: MIT */
/*
 * hyperos_cc_module.m -- Control Center button to reboot straight back into HyperOS.
 *
 * Built by darwin/userland/root26-darwin.sh into /hakios/lib/ControlCenter/Bundles/HyperOSModule.bundle
 * (and also copied into /System/Library/ControlCenter/Bundles/HyperOSModule.bundle by mkimage26.py).
 * Loaded on demand by SpringBoard via CCSModuleRepository hooks in components/rear/sb_rear.c so it works
 * immediately from boot_b without requiring a system27.apfs rebuild.
 *
 * Tapping shows a confirmation alert (Cancel / Restart) to prevent accidental reboots, then spawns
 * the setuid-root /hakios/bin/hakios-reboot-hyperos helper (kern.hakios.switch_hyperos=1 + reboot).
 */
#import <UIKit/UIKit.h>
#include <fcntl.h>
#include <spawn.h>
#include <string.h>
#include <unistd.h>

extern char **environ;

#define HYPEROS_ICON_PATH   @"/hakios/share/port-icon/hyperos@3x.png"
#define REBOOT_HELPER_PATH  "/hakios/bin/hakios-reboot-hyperos"

@protocol CCUIContentModuleContentViewController <NSObject>
@end
@protocol CCUIContentModule <NSObject>
@end

@interface CCUIButtonModuleView : UIControl
@end

@interface CCUIButtonModuleViewController : UIViewController <CCUIContentModuleContentViewController>
@property (retain, nonatomic) UIImage *glyphImage;
@property (retain, nonatomic) UIColor *glyphColor;
@property (retain, nonatomic) UIImage *selectedGlyphImage;
@property (retain, nonatomic) UIColor *selectedGlyphColor;
@property (nonatomic, getter=isSelected) BOOL selected;
@property (readonly, nonatomic) CCUIButtonModuleView *buttonView;
- (void)buttonTapped:(id)sender forEvent:(UIEvent *)event;
@end

static void
hcc_say(NSString *line)
{
	NSData *d = [[NSString stringWithFormat:@"hyperos-cc: %@\n", line] dataUsingEncoding:NSUTF8StringEncoding];
	int fd = open("/dev/console", O_WRONLY | O_NOCTTY | O_NONBLOCK);
	if (fd >= 0) {
		(void)write(fd, d.bytes, d.length);
		close(fd);
	}
}

static UIImage *
hyperos_glyph(void)
{
	/* Monochrome Xiaomi "MI" squircle template glyph (28x28 pt) matching native iOS Control Center style. */
	const CGSize sz = CGSizeMake(28.0, 28.0);
	UIGraphicsBeginImageContextWithOptions(sz, NO, UIScreen.mainScreen.scale);
	CGContextRef ctx = UIGraphicsGetCurrentContext();
	if (ctx != NULL) {
		/* Outer squircle badge filled solid white */
		CGRect box = CGRectMake(2.0, 2.0, 24.0, 24.0);
		UIBezierPath *badge = [UIBezierPath bezierPathWithRoundedRect:box cornerRadius:6.8];
		[[UIColor whiteColor] setFill];
		[badge fill];

		/* Punch out the iconic minimalist "MI" strokes so Control Center renders a crisp monochrome template */
		CGContextSetBlendMode(ctx, kCGBlendModeClear);
		[[UIColor clearColor] setFill];

		/* Left "M": outer arch (left vertical + top bar with rounded top-right corner + right vertical) */
		UIBezierPath *mOuter = [UIBezierPath bezierPath];
		/* Start bottom-left of M */
		[mOuter moveToPoint:CGPointMake(6.2, 19.2)];
		[mOuter addLineToPoint:CGPointMake(6.2, 9.2)];
		[mOuter addLineToPoint:CGPointMake(13.2, 9.2)];
		[mOuter addArcWithCenter:CGPointMake(13.2, 12.2) radius:3.0 startAngle:(CGFloat)(-M_PI_2) endAngle:0.0 clockwise:YES];
		[mOuter addLineToPoint:CGPointMake(16.2, 19.2)];
		[mOuter addLineToPoint:CGPointMake(14.1, 19.2)];
		[mOuter addLineToPoint:CGPointMake(14.1, 12.2)];
		[mOuter addArcWithCenter:CGPointMake(13.1, 12.2) radius:1.0 startAngle:0.0 endAngle:(CGFloat)(-M_PI_2) clockwise:NO];
		[mOuter addLineToPoint:CGPointMake(8.3, 11.2)];
		[mOuter addLineToPoint:CGPointMake(8.3, 19.2)];
		[mOuter closePath];
		[mOuter fill];

		/* Center vertical bar of "M" */
		UIBezierPath *mMid = [UIBezierPath bezierPathWithRect:CGRectMake(10.2, 13.0, 2.0, 6.2)];
		[mMid fill];

		/* Right "I" bar */
		UIBezierPath *iBar = [UIBezierPath bezierPathWithRect:CGRectMake(18.6, 9.2, 2.1, 10.0)];
		[iBar fill];

		UIImage *img = UIGraphicsGetImageFromCurrentImageContext();
		UIGraphicsEndImageContext();
		if (img != nil) {
			return [img imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
		}
	} else {
		UIGraphicsEndImageContext();
	}
	UIImageSymbolConfiguration *cfg = [UIImageSymbolConfiguration configurationWithPointSize:22.0
	                                                                                  weight:UIImageSymbolWeightMedium];
	UIImage *sym = [UIImage systemImageNamed:@"arrow.triangle.2.circlepath.circle.fill" withConfiguration:cfg];
	return [sym imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
}

static UIViewController *
hcc_top_presenter(UIViewController *origin)
{
	UIViewController *top = origin;
	while (top.parentViewController != nil) {
		top = top.parentViewController;
	}
	if (top.view.window == nil) {
		for (UIScene *sc in UIApplication.sharedApplication.connectedScenes) {
			if (![sc isKindOfClass:UIWindowScene.class]) continue;
			UIWindowScene *ws = (UIWindowScene *)sc;
			for (UIWindow *w in ws.windows) {
				if (!w.hidden && w.rootViewController != nil && w.isKeyWindow) {
					top = w.rootViewController;
					break;
				}
			}
		}
	}
	while (top.presentedViewController != nil) {
		top = top.presentedViewController;
	}
	return top;
}

@interface HKHyperOSViewController : CCUIButtonModuleViewController
@end

@implementation HKHyperOSViewController {
	BOOL _presentingAlert;
}

- (void)viewDidLoad
{
	[super viewDidLoad];
	UIImage *glyph = hyperos_glyph();
	self.glyphImage = glyph;
	self.selectedGlyphImage = glyph;
	self.selectedGlyphColor = [UIColor systemOrangeColor];
	self.selected = NO;
}

- (BOOL)shouldBeginTransitionToExpandedContentModule { return NO; }
- (BOOL)_canShowWhileLocked { return YES; }

- (void)buttonTapped:(id)sender forEvent:(UIEvent *)event
{
	(void)sender;
	(void)event;
	if (_presentingAlert) {
		return;
	}
	UIViewController *presenter = hcc_top_presenter(self);
	if (presenter == nil) {
		hcc_say(@"tap: no presenter VC available");
		return;
	}
	_presentingAlert = YES;
	BOOL zh = [NSLocale.preferredLanguages.firstObject hasPrefix:@"zh"];
	UIAlertController *ac = [UIAlertController
	    alertControllerWithTitle:zh ? @"切换到澎湃 OS？" : @"Switch to HyperOS?"
	                     message:zh ? @"手机将立即重启并直接进入澎湃 OS。" : @"Your phone will restart and boot into HyperOS."
	              preferredStyle:UIAlertControllerStyleAlert];
	__weak typeof(self) weakSelf = self;
	[ac addAction:[UIAlertAction actionWithTitle:zh ? @"取消" : @"Cancel"
	                                       style:UIAlertActionStyleCancel
	                                     handler:^(UIAlertAction *action) {
		(void)action;
		__strong typeof(weakSelf) strongSelf = weakSelf;
		if (strongSelf) strongSelf->_presentingAlert = NO;
		hcc_say(@"cancelled by user");
	}]];
	[ac addAction:[UIAlertAction actionWithTitle:zh ? @"重启切换" : @"Restart"
	                                       style:UIAlertActionStyleDestructive
	                                     handler:^(UIAlertAction *action) {
		(void)action;
		__strong typeof(weakSelf) strongSelf = weakSelf;
		if (strongSelf) strongSelf->_presentingAlert = NO;
		pid_t pid = 0;
		char *argv[] = { (char *)REBOOT_HELPER_PATH, NULL };
		int rc = posix_spawn(&pid, argv[0], NULL, NULL, argv, environ);
		hcc_say([NSString stringWithFormat:@"spawn %s rc=%d pid=%d", argv[0], rc, (int)pid]);
	}]];
	[presenter presentViewController:ac animated:YES completion:nil];
}

@end

@interface HKHyperOSModule : NSObject <CCUIContentModule>
@end

@implementation HKHyperOSModule {
	HKHyperOSViewController *_controller;
}

- (UIViewController *)contentViewController
{
	if (_controller == nil) {
		_controller = [[HKHyperOSViewController alloc] initWithNibName:nil bundle:nil];
	}
	return _controller;
}

@end
