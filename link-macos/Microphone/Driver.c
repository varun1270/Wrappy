// "Wrappy Microphone", for the Core Audio of macOS (see AudioServerPlugIn.h).
//
// It is made of two devices with the same clock. The apps see the first one, a microphone. The second one is hidden:
// Wrappy Link plays the sound of the phone on it, which is read by the first one at the same time.

#include <CoreAudio/AudioServerPlugIn.h>
#include <mach/mach_time.h>
#include <stdatomic.h>
#include <string.h>

enum { PLUGIN = kAudioObjectPlugInObject, MICROPHONE = 2, MICROPHONE_STREAM, FEED, FEED_STREAM };
enum { RATE = 48000, PERIOD = 16384, RING = 65536 }; // in frames

// the apps remember the microphone by its identifier: never change it
#define MICROPHONE_UID "com.wrappy.microphone"
#define FEED_UID "com.wrappy.microphone.feed"

static AudioServerPlugInHostRef host;
static atomic_int references = 1, running[2];
static uint64_t anchor; // the time of the first frame
static double ticks; // of the clock, in a frame
static float ring[RING];
static _Atomic int64_t written; // the first frame which is not written yet

static Boolean is_device(AudioObjectID object) { return object == MICROPHONE || object == FEED; }
static Boolean is_stream(AudioObjectID object) { return object == MICROPHONE_STREAM || object == FEED_STREAM; }

// MARK: Properties

static const AudioStreamBasicDescription format = {
    .mSampleRate = RATE,
    .mFormatID = kAudioFormatLinearPCM,
    .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsPacked,
    .mBytesPerPacket = 4, .mFramesPerPacket = 1, .mBytesPerFrame = 4, .mChannelsPerFrame = 1, .mBitsPerChannel = 32,
};

// Without data, only give the size.
static OSStatus give(const void *value, UInt32 size, UInt32 available, UInt32 *used, void *data) {
    if (data) {
        // a list can be read partially
        size = size < available ? size : available;
        memcpy(data, value, size);
    }
    *used = size;
    return noErr;
}

#define GIVE(TYPE, ...) do { \
    TYPE value[] = {__VA_ARGS__}; \
    if (data && available < sizeof(value[0])) return kAudioHardwareBadPropertySizeError; \
    return give(value, sizeof(value), available, used, data); \
} while (0)

static OSStatus nothing(UInt32 *used) {
    *used = 0;
    return noErr;
}

static OSStatus give_text(CFStringRef text, UInt32 available, UInt32 *used, void *data) {
    if (data) {
        if (available < sizeof(text)) return kAudioHardwareBadPropertySizeError;
        *(CFStringRef *) data = CFRetain(text); // released by the caller
    }
    *used = sizeof(text);
    return noErr;
}

static OSStatus plugin_property(const AudioObjectPropertyAddress *address, UInt32 qualifier_size, const void *qualifier,
                                UInt32 available, UInt32 *used, void *data) {
    switch (address->mSelector) {
        case kAudioObjectPropertyBaseClass: GIVE(AudioClassID, kAudioObjectClassID);
        case kAudioObjectPropertyClass: GIVE(AudioClassID, kAudioPlugInClassID);
        case kAudioObjectPropertyOwner: GIVE(AudioObjectID, kAudioObjectUnknown);
        case kAudioObjectPropertyManufacturer: return give_text(CFSTR("Wrappy"), available, used, data);
        case kAudioObjectPropertyOwnedObjects:
        case kAudioPlugInPropertyDeviceList: GIVE(AudioObjectID, MICROPHONE, FEED);
        case kAudioPlugInPropertyBoxList: return nothing(used);
        case kAudioPlugInPropertyTranslateUIDToBox: GIVE(AudioObjectID, kAudioObjectUnknown);
        case kAudioPlugInPropertyTranslateUIDToDevice: {
            AudioObjectID found = kAudioObjectUnknown;
            if (data) {
                if (qualifier_size != sizeof(CFStringRef) || !qualifier || !*(const CFStringRef *) qualifier)
                    return kAudioHardwareBadPropertySizeError;
                CFStringRef uid = *(const CFStringRef *) qualifier;
                if (CFEqual(uid, CFSTR(MICROPHONE_UID))) found = MICROPHONE;
                if (CFEqual(uid, CFSTR(FEED_UID))) found = FEED;
            }
            GIVE(AudioObjectID, found);
        }
        case kAudioPlugInPropertyResourceBundle: return give_text(CFSTR(""), available, used, data);
        default: return kAudioHardwareUnknownPropertyError;
    }
}

static OSStatus device_property(AudioObjectID object, const AudioObjectPropertyAddress *address,
                                UInt32 available, UInt32 *used, void *data) {
    Boolean microphone = object == MICROPHONE;
    AudioObjectPropertyScope mine = microphone ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput;
    Boolean here = address->mScope == mine || address->mScope == kAudioObjectPropertyScopeGlobal;
    switch (address->mSelector) {
        case kAudioObjectPropertyBaseClass: GIVE(AudioClassID, kAudioObjectClassID);
        case kAudioObjectPropertyClass: GIVE(AudioClassID, kAudioDeviceClassID);
        case kAudioObjectPropertyOwner: GIVE(AudioObjectID, PLUGIN);
        case kAudioObjectPropertyName:
            return give_text(microphone ? CFSTR("Wrappy Microphone") : CFSTR("Wrappy Microphone Feed"), available, used, data);
        case kAudioObjectPropertyManufacturer: return give_text(CFSTR("Wrappy"), available, used, data);
        case kAudioDevicePropertyDeviceUID:
            return give_text(microphone ? CFSTR(MICROPHONE_UID) : CFSTR(FEED_UID), available, used, data);
        case kAudioDevicePropertyModelUID: return give_text(CFSTR("Wrappy Microphone"), available, used, data);
        case kAudioDevicePropertyTransportType: GIVE(UInt32, kAudioDeviceTransportTypeVirtual);
        case kAudioDevicePropertyRelatedDevices: GIVE(AudioObjectID, object);
        case kAudioDevicePropertyClockDomain: GIVE(UInt32, 0);
        case kAudioDevicePropertyDeviceIsAlive: GIVE(UInt32, 1);
        case kAudioDevicePropertyDeviceIsRunning: GIVE(UInt32, atomic_load(&running[!microphone]) > 0);
        case kAudioDevicePropertyDeviceCanBeDefaultDevice: GIVE(UInt32, microphone && address->mScope == mine);
        case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice: GIVE(UInt32, 0);
        case kAudioDevicePropertyLatency:
        case kAudioDevicePropertySafetyOffset: GIVE(UInt32, 0);
        case kAudioObjectPropertyOwnedObjects:
        case kAudioDevicePropertyStreams:
            if (!here) return nothing(used);
            GIVE(AudioObjectID, object + 1);
        case kAudioObjectPropertyControlList: return nothing(used);
        case kAudioDevicePropertyNominalSampleRate: GIVE(Float64, RATE);
        case kAudioDevicePropertyAvailableNominalSampleRates: GIVE(AudioValueRange, {RATE, RATE});
        case kAudioDevicePropertyIsHidden: GIVE(UInt32, !microphone);
        case kAudioDevicePropertyZeroTimeStampPeriod: GIVE(UInt32, PERIOD);
        case kAudioDevicePropertyPreferredChannelsForStereo:
            GIVE(UInt32, 1, 1);
        case kAudioDevicePropertyPreferredChannelLayout:
            GIVE(AudioChannelLayout, {.mChannelLayoutTag = kAudioChannelLayoutTag_Mono});
        default: return kAudioHardwareUnknownPropertyError;
    }
}

static OSStatus stream_property(AudioObjectID object, const AudioObjectPropertyAddress *address,
                                UInt32 available, UInt32 *used, void *data) {
    Boolean microphone = object == MICROPHONE_STREAM;
    switch (address->mSelector) {
        case kAudioObjectPropertyBaseClass: GIVE(AudioClassID, kAudioObjectClassID);
        case kAudioObjectPropertyClass: GIVE(AudioClassID, kAudioStreamClassID);
        case kAudioObjectPropertyOwner: GIVE(AudioObjectID, object - 1);
        case kAudioObjectPropertyOwnedObjects: return nothing(used);
        case kAudioStreamPropertyIsActive: GIVE(UInt32, 1);
        case kAudioStreamPropertyDirection: GIVE(UInt32, microphone); // 1 is an input
        case kAudioStreamPropertyTerminalType:
            GIVE(UInt32, microphone ? kAudioStreamTerminalTypeMicrophone : kAudioStreamTerminalTypeLine);
        case kAudioStreamPropertyStartingChannel: GIVE(UInt32, 1);
        case kAudioStreamPropertyLatency: GIVE(UInt32, 0);
        case kAudioStreamPropertyVirtualFormat:
        case kAudioStreamPropertyPhysicalFormat: GIVE(AudioStreamBasicDescription, format);
        case kAudioStreamPropertyAvailableVirtualFormats:
        case kAudioStreamPropertyAvailablePhysicalFormats:
            GIVE(AudioStreamRangedDescription, {.mFormat = format, .mSampleRateRange = {RATE, RATE}});
        default: return kAudioHardwareUnknownPropertyError;
    }
}

static OSStatus property(AudioObjectID object, const AudioObjectPropertyAddress *address, UInt32 qualifier_size,
                         const void *qualifier, UInt32 available, UInt32 *used, void *data) {
    if (!address || !used) return kAudioHardwareIllegalOperationError;
    if (object == PLUGIN) return plugin_property(address, qualifier_size, qualifier, available, used, data);
    if (is_device(object)) return device_property(object, address, available, used, data);
    if (is_stream(object)) return stream_property(object, address, available, used, data);
    return kAudioHardwareBadObjectError;
}

static Boolean has_property(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client,
                            const AudioObjectPropertyAddress *address) {
    UInt32 used;
    return property(object, address, 0, NULL, 0, &used, NULL) == noErr;
}

// The only format can be chosen again.
static OSStatus is_settable(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client,
                            const AudioObjectPropertyAddress *address, Boolean *settable) {
    UInt32 used;
    OSStatus status = property(object, address, 0, NULL, 0, &used, NULL);
    if (status == noErr && !settable) return kAudioHardwareIllegalOperationError;
    if (status == noErr) {
        AudioObjectPropertySelector what = address->mSelector;
        *settable = (is_device(object) && what == kAudioDevicePropertyNominalSampleRate)
            || (is_stream(object) && (what == kAudioStreamPropertyVirtualFormat || what == kAudioStreamPropertyPhysicalFormat
                                      || what == kAudioStreamPropertyIsActive));
    }
    return status;
}

static OSStatus property_size(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client,
                              const AudioObjectPropertyAddress *address, UInt32 qualifier_size, const void *qualifier,
                              UInt32 *size) {
    return property(object, address, qualifier_size, qualifier, 0, size, NULL);
}

static OSStatus get_property(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client,
                             const AudioObjectPropertyAddress *address, UInt32 qualifier_size, const void *qualifier,
                             UInt32 available, UInt32 *used, void *data) {
    if (!data) return kAudioHardwareIllegalOperationError;
    return property(object, address, qualifier_size, qualifier, available, used, data);
}

static OSStatus set_property(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client,
                             const AudioObjectPropertyAddress *address, UInt32 qualifier_size, const void *qualifier,
                             UInt32 size, const void *data) {
    Boolean settable = false;
    OSStatus status = is_settable(driver, object, client, address, &settable);
    if (status != noErr) return status;
    if (!settable) return kAudioHardwareUnsupportedOperationError;
    switch (address->mSelector) {
        case kAudioDevicePropertyNominalSampleRate:
            if (size != sizeof(Float64)) return kAudioHardwareBadPropertySizeError;
            return *(const Float64 *) data == RATE ? noErr : kAudioHardwareIllegalOperationError;
        case kAudioStreamPropertyIsActive:
            return size == sizeof(UInt32) ? noErr : kAudioHardwareBadPropertySizeError;
        default: {
            if (size != sizeof(format)) return kAudioHardwareBadPropertySizeError;
            const AudioStreamBasicDescription *wanted = data;
            return wanted->mSampleRate == RATE && wanted->mFormatID == format.mFormatID && wanted->mChannelsPerFrame == 1
                && wanted->mBitsPerChannel == 32 ? noErr : kAudioDeviceUnsupportedFormatError;
        }
    }
}

// MARK: Sound

static OSStatus start(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client) {
    if (!is_device(object)) return kAudioHardwareBadObjectError;
    atomic_fetch_add(&running[object == FEED], 1);
    return noErr;
}

static OSStatus stop(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client) {
    if (!is_device(object)) return kAudioHardwareBadObjectError;
    if (atomic_fetch_sub(&running[object == FEED], 1) <= 0) atomic_store(&running[object == FEED], 0);
    return noErr;
}

static OSStatus zero_time(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client, Float64 *frame,
                          UInt64 *time, UInt64 *seed) {
    if (!is_device(object)) return kAudioHardwareBadObjectError;
    // the same for both, whenever they are started
    UInt64 periods = (UInt64) ((double) (mach_absolute_time() - anchor) / (ticks * PERIOD));
    *frame = (Float64) (periods * PERIOD);
    *time = anchor + (UInt64) ((double) periods * PERIOD * ticks);
    *seed = 1;
    return noErr;
}

static OSStatus will_do(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client, UInt32 operation,
                        Boolean *will, Boolean *in_place) {
    if (!is_device(object)) return kAudioHardwareBadObjectError;
    if (will) *will = operation == (object == MICROPHONE ? kAudioServerPlugInIOOperationReadInput
                                                         : kAudioServerPlugInIOOperationWriteMix);
    if (in_place) *in_place = true;
    return noErr;
}

static OSStatus around(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client, UInt32 operation,
                       UInt32 frames, const AudioServerPlugInIOCycleInfo *cycle) {
    return is_device(object) ? noErr : kAudioHardwareBadObjectError;
}

static void write_sound(const float *sound, int64_t frame, UInt32 count) {
    int64_t end = atomic_load(&written);
    // silence where nothing was played
    for (int64_t gap = end > frame - RING ? end : frame - RING; gap < frame; ++gap) {
        if (gap >= 0) ring[gap % RING] = 0;
    }
    for (UInt32 i = 0; i < count; ++i) ring[(frame + i) % RING] = sound[i];
    if (frame + count > end) atomic_store(&written, frame + count);
}

static void read_sound(float *sound, int64_t frame, UInt32 count) {
    int64_t end = atomic_load(&written);
    for (UInt32 i = 0; i < count; ++i) {
        int64_t wanted = frame + i;
        sound[i] = wanted >= 0 && wanted < end && wanted >= end - RING ? ring[wanted % RING] : 0;
    }
}

static OSStatus do_sound(AudioServerPlugInDriverRef driver, AudioObjectID object, AudioObjectID stream, UInt32 client,
                         UInt32 operation, UInt32 frames, const AudioServerPlugInIOCycleInfo *cycle, void *main, void *second) {
    if (!is_device(object) || stream != object + 1) return kAudioHardwareBadObjectError;
    if (!main || frames > RING / 2) return kAudioHardwareIllegalOperationError;
    if (operation == kAudioServerPlugInIOOperationReadInput) {
        read_sound(main, (int64_t) cycle->mInputTime.mSampleTime, frames);
    } else if (operation == kAudioServerPlugInIOOperationWriteMix && cycle->mOutputTime.mSampleTime >= 0) {
        write_sound(main, (int64_t) cycle->mOutputTime.mSampleTime, frames);
    }
    return noErr;
}

// MARK: Plug-in

static OSStatus initialize(AudioServerPlugInDriverRef driver, AudioServerPlugInHostRef given) {
    host = given;
    mach_timebase_info_data_t base;
    mach_timebase_info(&base);
    ticks = 1e9 / RATE * base.denom / base.numer;
    anchor = mach_absolute_time();
    return noErr;
}

static OSStatus no_device(AudioServerPlugInDriverRef driver, CFDictionaryRef description,
                          const AudioServerPlugInClientInfo *client, AudioObjectID *device) {
    return kAudioHardwareUnsupportedOperationError;
}
static OSStatus destroy_device(AudioServerPlugInDriverRef driver, AudioObjectID device) {
    return kAudioHardwareUnsupportedOperationError;
}
static OSStatus client(AudioServerPlugInDriverRef driver, AudioObjectID object, const AudioServerPlugInClientInfo *info) {
    return is_device(object) ? noErr : kAudioHardwareBadObjectError;
}
static OSStatus configuration(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt64 action, void *info) {
    return is_device(object) ? noErr : kAudioHardwareBadObjectError; // it never changes
}

static HRESULT query(void *driver, REFIID wanted, LPVOID *result);
static ULONG retain(void *driver) { return (ULONG) atomic_fetch_add(&references, 1) + 1; }
static ULONG release(void *driver) { return (ULONG) atomic_fetch_sub(&references, 1) - 1; }

static AudioServerPlugInDriverInterface interface = {
    NULL, query, retain, release, initialize, no_device, destroy_device, client, client, configuration, configuration,
    has_property, is_settable, property_size, get_property, set_property, start, stop, zero_time, will_do, around, do_sound,
    around,
};
static AudioServerPlugInDriverInterface *shared = &interface;

static HRESULT query(void *driver, REFIID wanted, LPVOID *result) {
    CFUUIDRef uuid = CFUUIDCreateFromUUIDBytes(NULL, wanted);
    Boolean known = CFEqual(uuid, IUnknownUUID) || CFEqual(uuid, kAudioServerPlugInDriverInterfaceUUID);
    CFRelease(uuid);
    if (!result) return kAudioHardwareIllegalOperationError;
    *result = known ? &shared : NULL;
    if (!known) return E_NOINTERFACE;
    retain(driver);
    return S_OK;
}

// Its name is in Info.plist.
__attribute__((visibility("default"))) void *WrappyMicrophone_Create(CFAllocatorRef allocator, CFUUIDRef type) {
    return CFEqual(type, kAudioServerPlugInTypeUUID) ? &shared : NULL;
}
