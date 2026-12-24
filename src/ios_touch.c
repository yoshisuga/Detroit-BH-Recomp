// iOS only (Objective-C, see the Makefile): on-screen controls, used instead of the framework's, which this game shows
// as dark shapes without labels. The look and the layout follow nxnative's (dm/ios/Sources/DmGamepad.m, MIT License,
// Copyright (c) 2026 jhaizhou): see-through shapes with an outline and a label that light up when they are held, close
// to the corners, the shoulder keys in a row above the stick and the face buttons. The labels are an Xbox controller's,
// as in the game's prompts.
//   The sticks float: a touch that lands on no control holds the left one in the left half of the screen, the right one
//   in the right third, centred where it lands. The left one's ring rests in the lower left corner, the right one's is
//   only drawn while it is held. Sliding a finger across the face buttons changes the button.
// The game reads controllers through GameController, so the touches worked out here are played on the invisible controls
// of a TCTouchController, which appears as one. They step aside while a real controller is connected.
#ifdef HOST_IOS
#import <CoreText/CoreText.h>
#import <GameController/GameController.h>
#import <TouchController/TouchController.h>
#import <UIKit/UIKit.h>
#include "prepare_shaders.h"

enum { A, B, X, Y, LT, LB, RT, RB, VIEW, MENU, LS, RS, KEYS, UP = KEYS, RIGHT, DOWN, LEFT, SHAPES };
enum { ON_KEY = 1, ON_FACE, ON_PAD, ON_STICK };   // what a touch holds; for a key or a stick its number << 8

// Sizes in units: 1 = 1/430 of the screen's height (at most 1.3 points). x is measured from the nearer side.
static const CGFloat
    CORNER_IN = 0.5,                                             // how far the corner controls reach into the safe area
    STICK_X = 81, CORNER_Y = 82, STICK_R = 77, KNOB_R = 30,      // left stick; CORNER_Y is the face buttons' too
    STICK_FULL = 0.8, STICK_DEAD = 0.1,        // times the ring's radius
    RIGHT_STICK_R = 60, LEFT_STICK_AREA = 0.5, RIGHT_STICK_AREA = 1.0 / 3,   // of the screen's width
    FACE_X = 81, FACE_GAP = 50, FACE_R = 27,
    TRIGGER_X = 50, TRIGGER_R = 26, BUMPER_X = 112, BUMPER_R = 24, CLICK_X = 165, CLICK_R = 17, ROW_GAP = 12,
    PILL_X = 38, PILL_Y = 22, PILL_W = 62, PILL_H = 28,          // Menu and View, from the middle of the top edge
    PAD_X = 231, PAD_Y = 64, PAD_R = 48, PAD_GRAB = 1.3, ARM_W = 17, ARM_IN = 11;
static const CGFloat PLAYED_SIZE = 200;   // of the invisible stick and direction pad, in points

static UIColor *grey(CGFloat white, CGFloat alpha) { return [UIColor colorWithWhite:white alpha:alpha]; }
static CGFloat distance(CGPoint a, CGPoint b) { return hypot(a.x - b.x, a.y - b.y); }
static CGPoint add(CGPoint a, CGFloat x, CGFloat y) { return CGPointMake(a.x + x, a.y + y); }

@interface DetroitTouchControls : UIView
- (GCController *)controller;
@end

@implementation DetroitTouchControls {
    TCTouchController *_played;
    TCButton *_button[KEYS];
    TCThumbstick *_thumbstick[2];
    TCDirectionPad *_direction_pad;
    BOOL _pad_down, _stick_down[2];
    NSMapTable<UITouch *, NSNumber *> *_held;
    UITouch *_stick_touch[2];
    CGPoint _stick_at[2], _stick_centre[2];   // while it is held
    uint32_t _down;                      // the shapes that are held, a bit each
    CAShapeLayer *_shape[SHAPES], *_ring[2], *_knob[2];
    CATextLayer *_label[KEYS];
    UIImpactFeedbackGenerator *_feedback;
}

static CAShapeLayer *new_shape(CALayer *parent) {
    CAShapeLayer *layer = [CAShapeLayer layer];
    layer.lineWidth = 1.5;
    layer.strokeColor = grey(1, 0.75).CGColor;
    layer.shadowOpacity = 0.35;          // the outline has to show on a white picture too
    layer.shadowRadius = 2;
    layer.shadowOffset = CGSizeZero;
    [parent addSublayer:layer];
    return layer;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self)
        return nil;
    self.multipleTouchEnabled = YES;
    self.backgroundColor = UIColor.clearColor;
    _held = [NSMapTable strongToStrongObjectsMapTable];
    _feedback = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    for (int i = 0; i < 2; i++) {
        _ring[i] = new_shape(self.layer);
        _knob[i] = new_shape(self.layer);
        _ring[i].hidden = _knob[i].hidden = i == 1;
    }
    static NSString *const names[KEYS] = { @"A", @"B", @"X", @"Y", @"LT", @"LB", @"RT", @"RB",
                                           @"VIEW", @"MENU", @"LS", @"RS" };
    for (int i = 0; i < SHAPES; i++) {
        _shape[i] = new_shape(self.layer);
        if (i >= KEYS)
            continue;
        CATextLayer *text = _label[i] = [CATextLayer layer];
        text.string = names[i];
        text.alignmentMode = kCAAlignmentCenter;
        text.shadowOpacity = 0.6;
        text.shadowRadius = 1.5;
        text.shadowOffset = CGSizeZero;
        [_shape[i] addSublayer:text];
    }
    [self makePlayedController];
    return self;
}

// ---------------- the controller the game sees ----------------

- (void)makePlayedController {
    TCTouchControllerDescriptor *descriptor = [TCTouchControllerDescriptor new];
    descriptor.device = MTLCreateSystemDefaultDevice();
    descriptor.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    descriptor.sampleCount = 1;
    _played = [[TCTouchController alloc] initWithDescriptor:descriptor];
    _played.size = _played.drawableSize = CGSizeMake(1000, 1000);
    NSArray<TCControlLabel *> *labels = @[
        TCControlLabel.buttonA, TCControlLabel.buttonB, TCControlLabel.buttonX, TCControlLabel.buttonY,
        TCControlLabel.buttonLeftTrigger, TCControlLabel.buttonLeftShoulder,
        TCControlLabel.buttonRightTrigger, TCControlLabel.buttonRightShoulder,
        TCControlLabel.buttonOptions, TCControlLabel.buttonMenu,
        TCControlLabel.leftThumbstickButton, TCControlLabel.rightThumbstickButton,
    ];
    for (int i = 0; i < KEYS; i++) {
        TCButtonDescriptor *button = [TCButtonDescriptor new];
        button.label = labels[(NSUInteger)i];
        button.anchor = TCControlLayoutAnchorCenter;
        button.size = CGSizeMake(50, 50);
        _button[i] = [_played addButtonWithDescriptor:button];
    }
    for (int i = 0; i < 2; i++) {
        TCThumbstickDescriptor *stick = [TCThumbstickDescriptor new];
        stick.label = i ? TCControlLabel.rightThumbstick : TCControlLabel.leftThumbstick;
        stick.anchor = TCControlLayoutAnchorCenter;
        stick.size = CGSizeMake(PLAYED_SIZE, PLAYED_SIZE);
        stick.stickSize = CGSizeMake(PLAYED_SIZE / 2, PLAYED_SIZE / 2);
        _thumbstick[i] = [_played addThumbstickWithDescriptor:stick];
    }
    TCDirectionPadDescriptor *pad = [TCDirectionPadDescriptor new];
    pad.compositeLabel = TCControlLabel.directionPad;
    pad.anchor = TCControlLayoutAnchorCenter;
    pad.size = CGSizeMake(PLAYED_SIZE, PLAYED_SIZE);
    pad.radial = YES;   // not digital: that one never reports down and left (iOS 27.2)
    _direction_pad = [_played addDirectionPadWithDescriptor:pad];
}
- (GCController *)controller { return _played.controller; }

static void play(id<TCControl> control, BOOL *was_down, BOOL down, CGFloat x, CGFloat y) {
    CGPoint at = add(control.position, x * PLAYED_SIZE / 2, y * PLAYED_SIZE / 2);
    if (down && !*was_down)
        [control handleTouchBeganAtPoint:control.position];
    if (down)
        [control handleTouchMovedAtPoint:at];
    else if (*was_down)
        [control handleTouchEndedAtPoint:control.position];
    *was_down = down;
}

- (void)setHidden:(BOOL)hidden {
    if (hidden == self.hidden && _played.connected != hidden)
        return;
    [super setHidden:hidden];
    [_held removeAllObjects];
    _stick_touch[0] = _stick_touch[1] = nil;
    [self update];
    if (hidden)
        [_played disconnect];
    else
        [_played connect];
}

// ---------------- where everything is ----------------

- (CGFloat)unit { return MIN(self.bounds.size.height / 430, 1.3); }
- (CGPoint)fromSide:(BOOL)right x:(CGFloat)x bottom:(CGFloat)y {
    UIEdgeInsets inset = self.safeAreaInsets;
    inset.left *= CORNER_IN;
    inset.right *= CORNER_IN;
    CGRect area = UIEdgeInsetsInsetRect(self.bounds, inset);
    CGFloat u = self.unit;
    return CGPointMake(right ? CGRectGetMaxX(area) - x * u : CGRectGetMinX(area) + x * u, CGRectGetMaxY(area) - y * u);
}
- (CGPoint)padCentre { return [self fromSide:NO x:PAD_X bottom:PAD_Y]; }
- (CGPoint)stickCentre:(int)i {
    return i || _stick_touch[i] ? _stick_centre[i] : [self fromSide:NO x:STICK_X bottom:CORNER_Y];
}
- (CGFloat)stickRadius:(int)i { return (i ? RIGHT_STICK_R : STICK_R) * self.unit; }
- (CGPoint)faceCentre { return [self fromSide:YES x:FACE_X bottom:CORNER_Y]; }
- (CGPoint)centreOf:(int)key {
    CGFloat gap = FACE_GAP * self.unit, row = CORNER_Y + STICK_R + ROW_GAP + TRIGGER_R;
    switch (key) {
    case A: return add(self.faceCentre, 0, gap);
    case B: return add(self.faceCentre, gap, 0);
    case X: return add(self.faceCentre, -gap, 0);
    case Y: return add(self.faceCentre, 0, -gap);
    case LT: case RT: return [self fromSide:key == RT x:TRIGGER_X bottom:row];
    case LB: case RB: return [self fromSide:key == RB x:BUMPER_X bottom:row];
    case LS: case RS: return [self fromSide:key == RS x:CLICK_X bottom:row];
    default: {
        CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
        return CGPointMake(CGRectGetMidX(safe) + (key == MENU ? PILL_X : -PILL_X) * self.unit,
                           CGRectGetMinY(safe) + PILL_Y * self.unit);
    }
    }
}
- (CGFloat)radiusOf:(int)key {
    return (key <= Y ? FACE_R : key == LT || key == RT ? TRIGGER_R : key == LB || key == RB ? BUMPER_R : CLICK_R) * self.unit;
}
- (CGRect)pill:(int)key {
    CGPoint c = [self centreOf:key];
    CGFloat w = PILL_W * self.unit, h = PILL_H * self.unit;
    return CGRectMake(c.x - w / 2, c.y - h / 2, w, h);
}

// ---------------- touches ----------------

- (int)keyAt:(CGPoint)p {   // not the face buttons
    for (int key = LT; key < KEYS; key++)
        if (key == VIEW || key == MENU ? CGRectContainsPoint(CGRectInset([self pill:key], -5 * self.unit, -10 * self.unit), p)
                                       : distance(p, [self centreOf:key]) <= [self radiusOf:key] * 1.35)
            return key;
    return -1;
}
// what a finger that comes down at p holds: 0 is nothing (the game gets the touch)
- (NSUInteger)holdAt:(CGPoint)p {
    int key = [self keyAt:p];
    if (key >= 0)
        return ON_KEY | (NSUInteger)key << 8;
    CGFloat u = self.unit, nearest = 1;
    NSUInteger hold = 0;
    CGFloat face = distance(p, self.faceCentre) / ((FACE_GAP + FACE_R * 1.6) * u);
    CGFloat pad = distance(p, self.padCentre) / (PAD_R * PAD_GRAB * u);
    if (face <= nearest) { nearest = face; hold = ON_FACE; }
    if (pad < nearest) hold = ON_PAD;
    if (!hold && !_stick_touch[0] && p.x < self.bounds.size.width * LEFT_STICK_AREA)
        hold = ON_STICK;
    if (!hold && !_stick_touch[1] && p.x >= self.bounds.size.width * (1 - RIGHT_STICK_AREA))
        hold = ON_STICK | 1 << 8;
    return hold;
}
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    return !self.hidden && [self holdAt:point] ? self : nil;
}
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *touch in touches) {
        CGPoint p = [touch locationInView:self];
        NSUInteger hold = [self holdAt:p];
        if (!hold)
            continue;
        [_held setObject:@(hold) forKey:touch];
        if ((hold & 0xff) == ON_STICK) {
            _stick_touch[hold >> 8] = touch;
            _stick_at[hold >> 8] = _stick_centre[hold >> 8] = p;
        }
    }
    [self update];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (int i = 0; i < 2; i++) {
        if (!_stick_touch[i])
            continue;
        CGPoint p = _stick_at[i] = [_stick_touch[i] locationInView:self], c = _stick_centre[i];
        CGFloat d = distance(p, c), r = [self stickRadius:i];
        if (d > r)   // the centre follows a finger that goes past the ring, so turning back responds at once
            _stick_centre[i] = add(p, (c.x - p.x) * r / d, (c.y - p.y) * r / d);
    }
    [self update];
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *touch in touches) {
        [_held removeObjectForKey:touch];
        for (int i = 0; i < 2; i++)
            if (_stick_touch[i] == touch)
                _stick_touch[i] = nil;
    }
    [self update];
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self touchesEnded:touches withEvent:event];
}

- (uint32_t)faceButtonsAt:(CGPoint)p {   // between two buttons both count
    uint32_t down = 0;
    for (int key = A; key <= Y; key++)
        if (distance(p, [self centreOf:key]) <= FACE_R * 1.25 * self.unit)
            down |= 1u << key;
    return down;
}
- (uint32_t)directionsAt:(CGPoint)p {   // eight of them, 45 degrees each
    CGPoint c = self.padCentre;
    if (distance(p, c) < PAD_R * 0.25 * self.unit)
        return 0;
    long eighth = lround(atan2(p.y - c.y, p.x - c.x) / M_PI_4) & 7;   // clockwise from the right
    static const uint32_t directions[8] = { 1u << RIGHT, 1u << RIGHT | 1u << DOWN, 1u << DOWN, 1u << DOWN | 1u << LEFT,
                                            1u << LEFT, 1u << LEFT | 1u << UP, 1u << UP, 1u << UP | 1u << RIGHT };
    return directions[eighth];
}
- (void)update {
    uint32_t down = 0;
    for (UITouch *touch in _held) {
        NSUInteger hold = [_held objectForKey:touch].unsignedIntegerValue;
        CGPoint p = [touch locationInView:self];
        if ((hold & 0xff) == ON_KEY)
            down |= 1u << (hold >> 8);
        else if ((hold & 0xff) == ON_FACE)
            down |= [self faceButtonsAt:p];
        else if ((hold & 0xff) == ON_PAD)
            down |= [self directionsAt:p];
    }
    if (down & ~_down) {
        [_feedback impactOccurredWithIntensity:0.6];
        [_feedback prepare];
    }
    for (int key = 0; key < KEYS; key++) {
        BOOL was = _down >> key & 1;
        play(_button[key], &was, down >> key & 1, 0, 0);
    }
    _down = down;
    CGFloat x = (down >> RIGHT & 1) - (CGFloat)(down >> LEFT & 1), y = (down >> DOWN & 1) - (CGFloat)(down >> UP & 1);
    CGFloat length = x && y ? M_SQRT1_2 : 1;
    play(_direction_pad, &_pad_down, x || y, x * length * 0.8, y * length * 0.8);
    for (int i = 0; i < 2; i++) {
        CGPoint offset = [self knobOffset:i];
        CGFloat r = [self stickRadius:i], d = hypot(offset.x, offset.y), dead = r * STICK_DEAD;
        CGFloat tilt = d > dead ? MIN((d - dead) / (r * STICK_FULL - dead), 1) / d : 0;
        play(_thumbstick[i], &_stick_down[i], _stick_touch[i] != nil, offset.x * tilt, offset.y * tilt);
    }
    [self show];
}
- (CGPoint)knobOffset:(int)i {
    if (!_stick_touch[i])
        return CGPointZero;
    CGPoint c = [self stickCentre:i];
    CGFloat x = _stick_at[i].x - c.x, y = _stick_at[i].y - c.y, scale = MIN(1, [self stickRadius:i] / MAX(hypot(x, y), 1));
    return CGPointMake(x * scale, y * scale);
}

// ---------------- the picture ----------------

static void set_path(CAShapeLayer *layer, CGPathRef path) {
    layer.path = path;
    // the shadow of the outline only: one of the whole shape would darken what is behind it
    CGPathRef outline = CGPathCreateCopyByStrokingPath(path, NULL, 2.5, kCGLineCapRound, kCGLineJoinRound, 4);
    layer.shadowPath = outline;
    CGPathRelease(outline);
    CGPathRelease(path);
}
static CGPathRef circle(CGPoint c, CGFloat r) {
    return CGPathCreateWithEllipseInRect(CGRectMake(c.x - r, c.y - r, 2 * r, 2 * r), NULL);
}
static CGPathRef drop(CGPoint c, CGFloat r, CGFloat angle, CGFloat rounding) {   // a circle with a tip at angle
    CGFloat d = r * 1.45, half = acos(r / d);
    CGPoint tip = add(c, d * cos(angle), d * sin(angle)), end = add(c, r * cos(angle + half), r * sin(angle + half));
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathMoveToPoint(path, NULL, c.x + r * cos(angle - half), c.y + r * sin(angle - half));
    CGPathAddArcToPoint(path, NULL, tip.x, tip.y, end.x, end.y, rounding);
    CGPathAddArc(path, NULL, c.x, c.y, r, angle + half, angle - half + 2 * M_PI, false);
    CGPathCloseSubpath(path);
    return path;
}
static CGPathRef arm(CGPoint c, CGFloat u, CGFloat angle) {   // one arm of the direction pad, its tip to the middle
    CGFloat w = ARM_W * u, in = ARM_IN * u, out = PAD_R * u;
    CGPoint v[5] = { { -w, -out }, { w, -out }, { w, -(in + w) }, { 0, -in }, { -w, -(in + w) } };
    for (int i = 0; i < 5; i++)
        v[i] = add(c, v[i].x * cos(angle) - v[i].y * sin(angle), v[i].x * sin(angle) + v[i].y * cos(angle));
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathMoveToPoint(path, NULL, (v[4].x + v[0].x) / 2, (v[4].y + v[0].y) / 2);
    for (int i = 0; i < 5; i++)
        CGPathAddArcToPoint(path, NULL, v[i].x, v[i].y, v[(i + 1) % 5].x, v[(i + 1) % 5].y, 6 * u);
    CGPathCloseSubpath(path);
    return path;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CGFloat u = self.unit;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (int key = 0; key < KEYS; key++) {
        CGPoint c = [self centreOf:key];
        CGFloat r = [self radiusOf:key], size = key <= Y ? 21 : key <= RB ? 16 : key <= MENU ? 12 : 13;
        if (key >= LT && key <= RB)   // the tip points to the near upper corner
            set_path(_shape[key], drop(c, r, key >= RT ? -M_PI_4 : -3 * M_PI_4, 4 * u));
        else if (key == VIEW || key == MENU)
            set_path(_shape[key], CGPathCreateWithRoundedRect([self pill:key], PILL_H * u / 2, PILL_H * u / 2, NULL));
        else
            set_path(_shape[key], circle(c, r));
        UIFont *font = [UIFont boldSystemFontOfSize:size * u];
        _label[key].font = (__bridge CFTypeRef)font;
        _label[key].fontSize = font.pointSize;
        _label[key].contentsScale = self.traitCollection.displayScale;
        _label[key].frame = CGRectMake(c.x - 40 * u, c.y - font.lineHeight / 2, 80 * u, font.lineHeight);
    }
    for (int i = 0; i < 4; i++)
        set_path(_shape[UP + i], arm(self.padCentre, u, i * M_PI_2));
    for (int i = 0; i < 2; i++) {
        set_path(_ring[i], circle(CGPointZero, [self stickRadius:i]));
        set_path(_knob[i], circle(CGPointZero, KNOB_R * u));
    }
    [CATransaction commit];
    [self show];
}
- (void)safeAreaInsetsDidChange {
    [super safeAreaInsetsDidChange];
    [self setNeedsLayout];
}
- (void)show {
    UIColor *idle = grey(0.2, 0.4), *held = grey(1, 0.6);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (int i = 0; i < SHAPES; i++) {
        BOOL down = _down >> i & 1;
        _shape[i].fillColor = (down ? held : idle).CGColor;
        if (i < KEYS) {
            _label[i].foregroundColor = (down ? grey(0, 0.85) : grey(1, 0.95)).CGColor;
            _label[i].shadowOpacity = down ? 0 : 0.6;
        }
    }
    for (int i = 0; i < 2; i++) {
        CGPoint c = [self stickCentre:i], offset = [self knobOffset:i];
        _ring[i].position = c;
        _knob[i].position = add(c, offset.x, offset.y);
        _ring[i].fillColor = grey(0.2, 0.2).CGColor;
        _knob[i].fillColor = (_stick_touch[i] ? held : idle).CGColor;
        if (i)
            _ring[i].hidden = _knob[i].hidden = !_stick_touch[i];
    }
    [CATransaction commit];
}
@end

// Once a second (src/ios_loading.c), so that connecting a controller, the shader preparation and a new window are all
// noticed: shows the controls while the game is played by touch.
void detroit_update_touch_controls(UIWindow *window) {
    static DetroitTouchControls *controls;
    const char *setting = getenv("RT_TOUCH_CONTROLS");
    if (!window || (setting && !atoi(setting)))
        return;
    if (!controls) {
        controls = [[DetroitTouchControls alloc] initWithFrame:window.bounds];
        controls.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [window addSubview:controls];   // above the game's windows, below its questions
    }
    BOOL another = NO;
    for (GCController *controller in GCController.controllers)
        another |= ![controller.productCategory isEqual:TCGameControllerProductCategoryTouchController];
    BOOL hide = another || detroit_preparation().running;
    if (hide != controls.hidden || (!hide && !controls.controller))
        controls.hidden = hide;
}
#endif
