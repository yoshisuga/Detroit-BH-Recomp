// iOS only (Objective-C, see the Makefile): what the player sees while shaders are compiled. That takes a phone
// minutes at the first visit to a place, on a black screen, or hours for the whole game (src/prepare_shaders.c).
// The phone also must not lock itself then: iOS stops an app that isn't in front.
#ifdef HOST_IOS
#import <UIKit/UIKit.h>
#include "prepare_shaders.h"
#include <stdint.h>

uint32_t detroit_pipelines_made(void);
uint64_t detroit_ns_since_present(void);
void detroit_update_touch_controls(UIWindow *window);   // src/ios_touch.c

#define SHOW_AFTER_NS 2000000000ull
#define RATE_SECONDS 60   // the time left is worked out from the last minute

static UIWindow *game_window(void) {
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
        if ([scene isKindOfClass:[UIWindowScene class]])
            for (UIWindow *window in ((UIWindowScene *)scene).windows)
                if (window.rootViewController)
                    return window;
    return nil;
}
static NSString *number(uint32_t n) {
    return [NSNumberFormatter localizedStringFromNumber:@(n) numberStyle:NSNumberFormatterDecimalStyle];
}

int detroit_ask_to_prepare(uint32_t done, uint32_t total) {
    dispatch_semaphore_t answered = dispatch_semaphore_create(0);
    __block int prepare = 0;
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *root = game_window().rootViewController;
        if (!root) {
            dispatch_semaphore_signal(answered);
            return;
        }
        NSString *so_far = done ? [NSString stringWithFormat:@"%@ of %@ are ready. ", number(done), number(total)] : @"";
        UIAlertController *alert = [UIAlertController
            alertControllerWithTitle:@"Prepare shaders?"
                             message:[so_far stringByAppendingString:
                                                 @"Preparing them ahead makes new places stutter less. The whole game can "
                                                 @"take hours: plug the phone in and keep the game open. You can stop at "
                                                 @"any time and go on later."]
                      preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:done ? @"Continue Preparing" : @"Prepare"
                                                  style:UIAlertActionStyleDefault
                                                handler:^(UIAlertAction *action) {
                                                    prepare = 1;
                                                    dispatch_semaphore_signal(answered);
                                                }]];
        UIAlertAction *play = [UIAlertAction actionWithTitle:@"Play Now"
                                                       style:UIAlertActionStyleCancel
                                                     handler:^(UIAlertAction *action) {
                                                         dispatch_semaphore_signal(answered);
                                                     }];
        [alert addAction:play];
        [root presentViewController:alert animated:YES completion:nil];
    });
    dispatch_semaphore_wait(answered, DISPATCH_TIME_FOREVER);
    return prepare;
}

static UIView *panel;
static UILabel *label;
static UIButton *stop_button;
static void make_panel(void) {
    label = [UILabel new];
    label.textColor = [UIColor colorWithWhite:0.85 alpha:1];
    label.font = [UIFont monospacedDigitSystemFontOfSize:15 weight:UIFontWeightRegular];
    label.textAlignment = NSTextAlignmentCenter;
    label.numberOfLines = 0;
    UIButtonConfiguration *look = [UIButtonConfiguration grayButtonConfiguration];
    look.title = @"Stop and Play";
    look.baseForegroundColor = UIColor.whiteColor;
    stop_button = [UIButton buttonWithConfiguration:look
                                      primaryAction:[UIAction actionWithHandler:^(UIAction *action) {
                                          detroit_stop_preparing();
                                          stop_button.enabled = NO;
                                      }]];
    UIStackView *stack = [[UIStackView alloc] initWithArrangedSubviews:@[ label, stop_button ]];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.alignment = UIStackViewAlignmentCenter;
    stack.spacing = 14;
    stack.layoutMarginsRelativeArrangement = YES;
    stack.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(16, 22, 16, 22);
    stack.backgroundColor = [UIColor colorWithWhite:0 alpha:0.8];
    stack.layer.cornerRadius = 14;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    panel = stack;
}
static void show_panel(NSString *text, BOOL can_stop) {
    UIWindow *window = game_window();
    if (!window)
        return;
    if (!panel)
        make_panel();
    if (panel.superview != window) {
        [window addSubview:panel];
        [NSLayoutConstraint activateConstraints:@[
            [panel.centerXAnchor constraintEqualToAnchor:window.centerXAnchor],
            [panel.centerYAnchor constraintEqualToAnchor:window.centerYAnchor]
        ]];
    }
    [window bringSubviewToFront:panel];
    label.text = text;
    stop_button.hidden = !can_stop;
    panel.userInteractionEnabled = can_stop;
    panel.hidden = NO;
}

static NSString *preparation_text(DetroitPreparation p) {
    static uint32_t history[RATE_SECONDS];
    static uint32_t seconds;
    uint32_t kept = seconds < RATE_SECONDS ? seconds : RATE_SECONDS;
    uint32_t before = kept ? history[(seconds - kept) % RATE_SECONDS] : p.done;
    history[seconds++ % RATE_SECONDS] = p.done;
    NSString *text = [NSString stringWithFormat:@"Preparing shaders: %@ of %@", number(p.done), number(p.total)];
    if (p.stopping)
        return [text stringByAppendingString:@"\nStopping…"];
    if (kept >= 20 && p.done > before) {
        uint32_t minutes = (uint32_t)((uint64_t)(p.total - p.done) * kept / (p.done - before) / 60) + 1;
        text = minutes >= 60 ? [text stringByAppendingFormat:@"\nAbout %u h %u min left", minutes / 60, minutes % 60]
                             : [text stringByAppendingFormat:@"\nAbout %u min left", minutes];
    }
    return [text stringByAppendingString:@"\nKeep the game open."];
}

static void update(void) {
    static uint32_t before, first;
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    detroit_update_touch_controls(game_window());
    DetroitPreparation preparation = detroit_preparation();
    uint32_t made = detroit_pipelines_made();
    BOOL working = made != before;
    before = made;
    if (preparation.running) {
        first = made;
        show_panel(preparation_text(preparation), YES);
    } else if (detroit_ns_since_present() < SHOW_AFTER_NS) {
        first = made;
        panel.hidden = YES;
    } else if (working || (panel && !panel.hidden)) {
        show_panel([NSString stringWithFormat:@"Preparing shaders: %@\nKeep the game open.", number(made - first)], NO);
    }
}

__attribute__((constructor)) static void start_loading_text(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *timer) { update(); }];
    });
}
#endif
