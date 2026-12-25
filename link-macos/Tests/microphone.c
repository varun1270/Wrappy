// Run by test.sh: check the driver of the microphone as coreaudiod uses it, without installing it.
#include <CoreAudio/AudioServerPlugIn.h>
#include <mach/mach_time.h>
#include <math.h>
#include <stdio.h>

static int failures;
static void check(int ok, const char *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static AudioServerPlugInDriverRef driver;

static OSStatus get(AudioObjectID object, UInt32 what, UInt32 scope, UInt32 size, void *data, UInt32 *used) {
    AudioObjectPropertyAddress address = {what, scope, 0};
    return (*driver)->GetPropertyData(driver, object, 0, &address, 0, NULL, size, used, data);
}

static UInt32 number(AudioObjectID object, UInt32 what, UInt32 scope) {
    UInt32 value = 0xdead, used = 0;
    return get(object, what, scope, 4, &value, &used) == noErr && used == 4 ? value : 0xdead;
}

int main(int count, char **arguments) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *) arguments[1], strlen(arguments[1]), true);
    CFPlugInRef plugin = CFPlugInCreate(NULL, url);
    CFArrayRef factories = plugin ? CFPlugInFindFactoriesForPlugInTypeInPlugIn(kAudioServerPlugInTypeUUID, plugin) : NULL;
    if (!factories || CFArrayGetCount(factories) != 1) return printf("FAIL  the driver is not found\n"), 1;
    IUnknownVTbl **unknown = CFPlugInInstanceCreate(NULL, CFArrayGetValueAtIndex(factories, 0), kAudioServerPlugInTypeUUID);
    if (!unknown || (*unknown)->QueryInterface(unknown, CFUUIDGetUUIDBytes(kAudioServerPlugInDriverInterfaceUUID),
                                               (LPVOID *) &driver) != S_OK) return printf("FAIL  it does not start\n"), 1;
    check((*driver)->Initialize(driver, NULL) == noErr, "the driver of the microphone starts");

    const UInt32 all = kAudioObjectPropertyScopeGlobal, in = kAudioObjectPropertyScopeInput, out = kAudioObjectPropertyScopeOutput;
    AudioObjectID devices[4] = {0};
    UInt32 used = 0;
    get(kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList, all, sizeof(devices), devices, &used);
    AudioObjectID mic = devices[0], feed = devices[1], stream[2] = {0};
    check(used == 8 && number(mic, kAudioDevicePropertyIsHidden, all) == 0 && number(feed, kAudioDevicePropertyIsHidden, all) == 1,
          "with a microphone and a hidden device");
    get(mic, kAudioDevicePropertyStreams, in, 4, &stream[0], &used);
    get(feed, kAudioDevicePropertyStreams, out, 4, &stream[1], &used);
    UInt32 none = 1;
    get(mic, kAudioDevicePropertyStreams, out, 4, &stream[0], &none);
    check(number(stream[0], kAudioStreamPropertyDirection, all) == 1 && number(stream[1], kAudioStreamPropertyDirection, all) == 0
          && none == 0, "one receives what the other plays");
    check(number(mic, kAudioDevicePropertyDeviceCanBeDefaultDevice, in) == 1
          && number(mic, kAudioDevicePropertyDeviceCanBeDefaultDevice, out) == 0
          && number(feed, kAudioDevicePropertyDeviceCanBeDefaultDevice, out) == 0, "the hidden one is never chosen by macOS");
    CFStringRef name = NULL, uid = CFSTR("com.wrappy.microphone.feed");
    get(mic, kAudioObjectPropertyName, all, sizeof(name), &name, &used);
    check(name && CFEqual(name, CFSTR("Wrappy Microphone")), "it has its name");
    AudioObjectPropertyAddress translate = {kAudioPlugInPropertyTranslateUIDToDevice, all, 0};
    AudioObjectID found = 0;
    (*driver)->GetPropertyData(driver, kAudioObjectPlugInObject, 0, &translate, sizeof(uid), &uid, 4, &used, &found);
    check(found == feed, "and is found by its identifier");

    // each property tells its size, and refuses less
    static const UInt32 selectors[] = {'clas', 'bcls', 'stdv', 'lnam', 'uid ', 'muid', 'tran', 'livn', 'goin', 'nsrt', 'nsr#',
        'stm#', 'ownd', 'ring', 'ltnc', 'saft', 'srnd', 'dch2', 'sdir', 'term', 'schn', 'sfmt', 'pft ', 'sfma', 'pfta', 'xxxx'};
    int wrong = 0;
    for (AudioObjectID object = 1; object <= 6; ++object) {
        for (unsigned i = 0; i < sizeof(selectors) / 4; ++i) {
            AudioObjectPropertyAddress address = {selectors[i], all, 0};
            char data[512];
            UInt32 size = 0, given = 0;
            Boolean has = (*driver)->HasProperty(driver, object, 0, &address);
            OSStatus status = (*driver)->GetPropertyDataSize(driver, object, 0, &address, 0, NULL, &size);
            OSStatus read = (*driver)->GetPropertyData(driver, object, 0, &address, 0, NULL, sizeof(data), &given, data);
            wrong += has != (status == noErr) || (status == noErr) != (read == noErr) || (status == noErr && size != given);
            if (status == noErr && size >= 4)
                wrong += (*driver)->GetPropertyData(driver, object, 0, &address, 0, NULL, 1, &given, data) == noErr;
        }
    }
    check(wrong == 0, "its properties are consistent");

    check((*driver)->StartIO(driver, mic, 1) == noErr && (*driver)->StartIO(driver, feed, 2) == noErr
          && number(mic, kAudioDevicePropertyDeviceIsRunning, all) == 1, "both start");
    Float64 frame[2];
    UInt64 time[2], seed[2];
    (*driver)->GetZeroTimeStamp(driver, mic, 1, &frame[0], &time[0], &seed[0]);
    (*driver)->GetZeroTimeStamp(driver, feed, 2, &frame[1], &time[1], &seed[1]);
    check(frame[0] == frame[1] && time[0] == time[1] && time[0] <= mach_absolute_time(), "with the same clock");

    float sound[512], heard[512];
    AudioServerPlugInIOCycleInfo cycle = {0};
    int same = 1;
    for (int block = 0; block < 400; ++block) { // more than the memory of the driver
        for (int i = 0; i < 512; ++i) sound[i] = sinf((block * 512 + i) * 0.05f);
        cycle.mOutputTime.mSampleTime = cycle.mInputTime.mSampleTime = 1000 + block * 512;
        (*driver)->DoIOOperation(driver, feed, stream[1], 2, kAudioServerPlugInIOOperationWriteMix, 512, &cycle, sound, NULL);
        (*driver)->DoIOOperation(driver, mic, mic + 1, 1, kAudioServerPlugInIOOperationReadInput, 512, &cycle, heard, NULL);
        same &= !memcmp(sound, heard, sizeof(sound));
    }
    check(same, "the microphone hears exactly what is played");
    float loudest = 0;
    cycle.mInputTime.mSampleTime += 512; // nothing is played anymore
    (*driver)->DoIOOperation(driver, mic, mic + 1, 1, kAudioServerPlugInIOOperationReadInput, 512, &cycle, heard, NULL);
    for (int i = 0; i < 512; ++i) loudest = fmaxf(loudest, fabsf(heard[i]));
    cycle.mOutputTime.mSampleTime += 5000; // played again later: the old sound must not come back
    (*driver)->DoIOOperation(driver, feed, stream[1], 2, kAudioServerPlugInIOOperationWriteMix, 512, &cycle, sound, NULL);
    cycle.mInputTime.mSampleTime += 1000;
    (*driver)->DoIOOperation(driver, mic, mic + 1, 1, kAudioServerPlugInIOOperationReadInput, 512, &cycle, heard, NULL);
    for (int i = 0; i < 512; ++i) loudest = fmaxf(loudest, fabsf(heard[i]));
    check(loudest == 0, "then it is silent");
    (*driver)->StopIO(driver, mic, 1);
    check(number(mic, kAudioDevicePropertyDeviceIsRunning, all) == 0, "and it stops");
    return failures != 0;
}
