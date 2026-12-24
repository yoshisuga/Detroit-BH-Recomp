// The on-screen controls (src/ios_touch.c) over a picture, without the game, for the iOS Simulator: run.sh builds and
// starts it. It presses every control in turn and prints what a game reads from the controller.
#import <GameController/GameController.h>
#import <TouchController/TouchController.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#include "prepare_shaders.h"
void detroit_update_touch_controls(UIWindow *window);
static BOOL preparing = YES, real_controller;   // what the controls have to step aside for
DetroitPreparation detroit_preparation(void) { return (DetroitPreparation){ .running = preparing }; }
static NSArray *(*all_controllers)(id, SEL);
static NSArray *controllers(id self, SEL command) {   // the Simulator passes on a controller of the Mac's: only when wanted
    NSMutableArray *list = [NSMutableArray array];
    for (GCController *c in all_controllers(self, command))
        if (real_controller || [c.productCategory isEqual:TCGameControllerProductCategoryTouchController]) [list addObject:c];
    return list;
}

@interface FakeTouch : UITouch
@property CGPoint at;
@end
@implementation FakeTouch
- (CGPoint)locationInView:(UIView *)view { return self.at; }
@end
@interface Landscape : UIViewController
@end
@implementation Landscape
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
@end
@interface Preview : UIResponder <UIWindowSceneDelegate, UIApplicationDelegate>
@property(nonatomic, strong) UIWindow *window;
@end
static void (^check)(const char *);
@implementation Preview
- (UISceneConfiguration *)application:(UIApplication *)app configurationForConnectingSceneSession:(UISceneSession *)session
                              options:(UISceneConnectionOptions *)options {
    UISceneConfiguration *c = [[UISceneConfiguration alloc] initWithName:@"Preview" sessionRole:session.role];
    c.delegateClass = Preview.class;
    return c;
}
static NSString *state(void) {
    GCExtendedGamepad *g = nil;
    for (GCController *c in GCController.controllers)   // the Simulator also passes on the Mac's controllers
        if ([c.productCategory isEqual:TCGameControllerProductCategoryTouchController]) g = c.extendedGamepad;
    if (!g) return @"no controller";
    NSMutableString *s = [NSMutableString string];
    NSDictionary *buttons = @{ @"A": g.buttonA, @"B": g.buttonB, @"X": g.buttonX, @"Y": g.buttonY, @"LT": g.leftTrigger,
        @"RT": g.rightTrigger, @"LB": g.leftShoulder, @"RB": g.rightShoulder, @"MENU": g.buttonMenu,
        @"VIEW": g.buttonOptions ?: NSNull.null, @"LS": g.leftThumbstickButton ?: NSNull.null,
        @"RS": g.rightThumbstickButton ?: NSNull.null, @"up": g.dpad.up, @"down": g.dpad.down, @"left": g.dpad.left,
        @"right": g.dpad.right };
    for (NSString *name in buttons)
        if (buttons[name] == NSNull.null) [s appendFormat:@"(no %@) ", name];
        else if ([buttons[name] isPressed]) [s appendFormat:@"%@ ", name];
    [s appendFormat:@"L %+.2f %+.2f R %+.2f %+.2f", g.leftThumbstick.xAxis.value, g.leftThumbstick.yAxis.value,
                    g.rightThumbstick.xAxis.value, g.rightThumbstick.yAxis.value];
    return s;
}
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    UIImageView *picture = [[UIImageView alloc] initWithImage:[UIImage imageNamed:@"picture.png"]];
    picture.contentMode = UIViewContentModeScaleAspectFit;
    picture.backgroundColor = UIColor.blackColor;
    self.window.rootViewController = [Landscape new];
    self.window.rootViewController.view = picture;
    [self.window makeKeyAndVisible];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        check = ^(const char *when) {
            detroit_update_touch_controls(self.window); detroit_update_touch_controls(self.window);
            printf("%s: %s\n", when, self.window.subviews.lastObject.hidden ? "hidden" : "shown"); };
        check("preparing"); preparing = NO; check("playing");
        preparing = YES; check("preparing"); preparing = NO; check("playing");
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self press]; });
    });
}
- (void)press {
    for (GCController *c in GCController.controllers) printf("controller: %s, %s\n", c.vendorName.UTF8String, c.productCategory.UTF8String);
    UIView *v = self.window.subviews.lastObject;
    CGPoint (^centre)(int) = ^(int key) {
        NSInvocation *i = [NSInvocation invocationWithMethodSignature:[v methodSignatureForSelector:@selector(centreOf:)]];
        i.selector = @selector(centreOf:); [i setArgument:&key atIndex:2]; [i invokeWithTarget:v];
        CGPoint p; [i getReturnValue:&p]; return p; };
    CGFloat u = MIN(v.bounds.size.height / 430, 1.3), w = v.bounds.size.width;
    CGPoint pad = [[v valueForKey:@"padCentre"] CGPointValue], stick = CGPointMake(pad.x - 150 * u, pad.y - 18 * u);
    NSMutableArray *steps = [NSMutableArray array];   // name, down at, moved to
    NSArray *names = @[ @"A", @"B", @"X", @"Y", @"LT", @"LB", @"RT", @"RB", @"VIEW", @"MENU", @"LS", @"RS" ];
    for (int k = 0; k < 12; k++) [steps addObject:@[ names[k], @(centre(k)), @(centre(k)) ]];
    void (^step)(NSString *, CGPoint, CGFloat, CGFloat) = ^(NSString *n, CGPoint a, CGFloat x, CGFloat y) {
        [steps addObject:@[ n, @(a), @(CGPointMake(a.x + x * u, a.y + y * u)) ]]; };
    step(@"pad up", pad, 0, -35); step(@"pad right", pad, 35, 0); step(@"pad down", pad, 0, 35); step(@"pad left", pad, -35, 0);
    step(@"pad up-right", pad, 28, -28);
    step(@"left stick right", stick, 77, 0); step(@"left stick up", stick, 0, -77); step(@"left stick half left", stick, -34, 0);
    CGFloat h = v.bounds.size.height;
    step(@"left, near the top", CGPointMake(w * 0.1, h * 0.15), 0, 60); step(@"left, near the middle", CGPointMake(w * 0.45, h * 0.4), -60, 0);
    step(@"left, past the ring", CGPointMake(w * 0.1, h * 0.3), 200, 0);
    CGPoint free = CGPointMake(w - 160 * u, 100 * u);
    step(@"right stick up", free, 0, -60); step(@"right stick right", free, 90, 0);
    step(@"slide A to B", centre(0), 50, -50); step(@"picture", CGPointMake(w * 0.58, h / 2), 0, 0);
    [self next:steps view:v];
}
- (void)next:(NSMutableArray *)steps view:(UIView *)v {
    if (!steps.count) { printf("released: %s\n", state().UTF8String);
        real_controller = YES; printf("%lu controllers, ", (unsigned long)GCController.controllers.count); check("all of the Mac's too");
        real_controller = NO; check("playing"); puts("done"); fflush(stdout); [self hold:v]; return; }
    NSArray *s = steps.firstObject; [steps removeObjectAtIndex:0];
    FakeTouch *t = [FakeTouch new]; t.at = [s[1] CGPointValue];
    BOOL ours = [v hitTest:t.at withEvent:nil] == v;
    if (ours) { [v touchesBegan:[NSSet setWithObject:t] withEvent:nil]; t.at = [s[2] CGPointValue]; [v touchesMoved:[NSSet setWithObject:t] withEvent:nil]; }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 80 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        printf("%-22s %s\n", [s[0] UTF8String], ours ? state().UTF8String : "goes to the game"); fflush(stdout);
        if (ours) [v touchesEnded:[NSSet setWithObject:t] withEvent:nil];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [self next:steps view:v]; });
    });
}
- (void)hold:(UIView *)v {   // for the picture: A, the left stick and the right stick are held
    static NSMutableArray *kept; kept = [NSMutableArray array];
    CGFloat u = MIN(v.bounds.size.height / 430, 1.3), w = v.bounds.size.width, h = v.bounds.size.height;
    if (!atoi(getenv("HOLD") ?: "0")) return;
    CGPoint face = [[v valueForKey:@"faceCentre"] CGPointValue], pad = [[v valueForKey:@"padCentre"] CGPointValue];
    CGPoint from[] = { { face.x, face.y + 50 * u }, { w * 0.2, h * 0.3 }, { w - 120 * u, h * 0.35 } };
    CGPoint to[] = { from[0], { from[1].x + 40 * u, from[1].y - 40 * u }, { from[2].x + 30 * u, from[2].y - 30 * u } };
    for (int i = 0; i < 3; i++) { FakeTouch *t = [FakeTouch new]; [kept addObject:t]; t.at = from[i];
        [v touchesBegan:[NSSet setWithObject:t] withEvent:nil]; t.at = to[i]; [v touchesMoved:[NSSet setWithObject:t] withEvent:nil]; }
}
@end
int main(int argc, char **argv) { @autoreleasepool {
    all_controllers = (void *)method_setImplementation(class_getClassMethod(GCController.class, @selector(controllers)), (IMP)controllers);
    return UIApplicationMain(argc, argv, nil, @"Preview"); } }
