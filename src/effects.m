#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <dlfcn.h>
#import <stdatomic.h>
#import "click.h"
#import "effects.h"
#import "guard.h"

// ── trackpad motor (private API, resolved at run time) ──

static dispatch_queue_t motor_queue, sound_queue;
static atomic_bool motor_ready, motor_busy;
static CFTypeRef motor;
static int (*actuate)(CFTypeRef, int32_t, uint32_t, float, float);

void effects_open(void *lib, void *trackpad) {
    int (*get_id)(void *, uint64_t *) = (int (*)(void *, uint64_t *))dlsym(lib, "MTDeviceGetDeviceID");
    CFTypeRef (*create)(uint64_t) = (CFTypeRef (*)(uint64_t))dlsym(lib, "MTActuatorCreateFromDeviceID");
    int (*open)(CFTypeRef, uint32_t) = (int (*)(CFTypeRef, uint32_t))dlsym(lib, "MTActuatorOpen");
    actuate = (int (*)(CFTypeRef, int32_t, uint32_t, float, float))dlsym(lib, "MTActuatorActuate");
    if (!get_id || !create || !open || !actuate) return;
    dispatch_async(motor_queue, ^{
        uint64_t device = 0;
        if (get_id(trackpad, &device) == 0 && (motor = create(device)) && open(motor, 0) == 0)
            atomic_store(&motor_ready, true);
    });
}

static void pulse(int strength) {
    if (!atomic_load(&motor_ready) || atomic_exchange(&motor_busy, true)) return;   // never queue up
    dispatch_async(motor_queue, ^{
        actuate(motor, strength, 0, 0, 0);
        atomic_store(&motor_busy, false);
    });
}

// ── sound ──

typedef struct { float volume, pitch; int heavy; } click_request;
static click_request requests[8];
static atomic_uint asked;                  // written by the mover queue
static unsigned played;                    // audio thread only
static click_synth synth;                  // audio thread only
static AudioUnit output;                   // sound queue only
static atomic_bool sounding, waking;
static double last_sound;

static OSStatus render(void *ctx, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *when,
                       UInt32 bus, UInt32 frames, AudioBufferList *io) {
    (void)ctx; (void)flags; (void)when; (void)bus;
    unsigned want = atomic_load_explicit(&asked, memory_order_acquire);
    if (want - played > 2) played = want - 2;                // skip a backlog
    for (; played != want; played++) {
        click_request r = requests[played % 8];
        click_start(&synth, r.volume, r.pitch, r.heavy);
    }
    float *first = io->mBuffers[0].mData;
    click_render(&synth, first, (int)frames, 48000);
    for (UInt32 b = 1; b < io->mNumberBuffers; b++) memcpy(io->mBuffers[b].mData, first, frames * sizeof(float));
    return noErr;
}

static bool open_output(void) {
    if (output) return true;
    AudioComponentDescription want = {.componentType = kAudioUnitType_Output,
                                      .componentSubType = kAudioUnitSubType_DefaultOutput,
                                      .componentManufacturer = kAudioUnitManufacturer_Apple};
    AudioComponent c = AudioComponentFindNext(NULL, &want);
    AudioUnit u = NULL;
    if (!c || AudioComponentInstanceNew(c, &u) != noErr) return false;
    AudioStreamBasicDescription f = {
        .mSampleRate = 48000, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket = 4, .mFramesPerPacket = 1, .mBytesPerFrame = 4, .mChannelsPerFrame = 2, .mBitsPerChannel = 32};
    AURenderCallbackStruct cb = {render, NULL};
    if (AudioUnitSetProperty(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f) != noErr ||
        AudioUnitSetProperty(u, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb) != noErr ||
        AudioUnitInitialize(u) != noErr) {
        AudioComponentInstanceDispose(u);
        return false;
    }
    output = u;
    return true;
}

static void sound(double volume, double pitch, bool heavy) {
    unsigned n = atomic_load(&asked);
    requests[n % 8] = (click_request){(float)volume, (float)pitch, heavy};
    atomic_store_explicit(&asked, n + 1, memory_order_release);
    last_sound = guard_now();
    if (atomic_load(&sounding) || atomic_exchange(&waking, true)) return;
    dispatch_async(sound_queue, ^{
        if (open_output() && AudioOutputUnitStart(output) == noErr) atomic_store(&sounding, true);
        atomic_store(&waking, false);
    });
}

// ── called by the mover ──

void effects_init(void) {
    dispatch_queue_attr_t fast = dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0);
    motor_queue = dispatch_queue_create("trackball.motor", fast);
    sound_queue = dispatch_queue_create("trackball.sound", fast);
}

void effects_play(int haptics, double volume, double pitch, bool heavy) {
    if (haptics > 0) pulse(heavy && haptics < 6 ? haptics + 1 : haptics);
    if (volume > 0) sound(volume, pitch, heavy);
}

void effects_rest(void) {
    if (!atomic_load(&sounding) || guard_now() - last_sound < 5 || atomic_exchange(&waking, true)) return;
    atomic_store(&sounding, false);
    dispatch_async(sound_queue, ^{
        AudioOutputUnitStop(output);
        atomic_store(&waking, false);
    });
}
