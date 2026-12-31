/* What ETADriver.c and test_driver.c use of CoreAudio and CoreFoundation, for a computer that isn't a Mac. SPDX-License-Identifier: MIT
 * The numbers were compared with the bindings that the objc2-core-audio crate makes from Apple's headers; the UUID of the interface was not. */
#ifndef STUB_COREAUDIO_H
#define STUB_COREAUDIO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#pragma clang diagnostic ignored "-Wfour-char-constants"
#pragma clang diagnostic ignored "-Wmultichar"

typedef uint8_t Boolean;
typedef uint32_t UInt32, AudioObjectID, AudioClassID, AudioObjectPropertySelector, AudioObjectPropertyScope, AudioObjectPropertyElement, ULONG;
typedef uint64_t UInt64;
typedef int32_t OSStatus, HRESULT;
typedef float Float32;
typedef double Float64;
typedef void *LPVOID;
#define S_OK 0
#define E_NOINTERFACE ((HRESULT)0x80000004L)

/* ---- CoreFoundation ---- */
typedef const struct cf_object *CFTypeRef, *CFStringRef, *CFUUIDRef, *CFDictionaryRef;
typedef const void *CFAllocatorRef;
typedef struct { uint8_t byte[16]; } CFUUIDBytes, REFIID;
enum { kCFCompareEqualTo = 0, kCFStringEncodingUTF8 = 0x08000100 };
CFStringRef mac_cfstr(const char *s);
#define CFSTR(s) mac_cfstr(s)
CFStringRef CFStringCreateWithCString(CFAllocatorRef a, const char *s, uint32_t encoding);
long CFStringCompare(CFStringRef a, CFStringRef b, unsigned long how);
unsigned char CFEqual(CFTypeRef a, CFTypeRef b);
void CFRelease(CFTypeRef o);
CFUUIDRef mac_uuid(const char *hex);
CFUUIDRef CFUUIDCreateFromUUIDBytes(CFAllocatorRef a, CFUUIDBytes b);
CFUUIDBytes CFUUIDGetUUIDBytes(CFUUIDRef u);
#define IUnknownUUID                         mac_uuid("0000000000000000C000000000000046")
#define kAudioServerPlugInTypeUUID           mac_uuid("443ABAB8E7B3491AB985BEB9187030DB")
#define kAudioServerPlugInDriverInterfaceUUID mac_uuid("EEA5773DCC4349F18E008F96E7D23B17")

/* ---- CoreAudio ---- */
#define kAudioControlPropertyElement 'celm'
#define kAudioControlPropertyScope 'cscp'
#define kAudioDeviceClassID 'adev'
#define kAudioDeviceClockAlgorithmSimpleIIR 'iirf'
#define kAudioDevicePropertyAvailableNominalSampleRates 'nsr#'
#define kAudioDevicePropertyClockAlgorithm 'clok'
#define kAudioDevicePropertyClockDomain 'clkd'
#define kAudioDevicePropertyClockIsStable 'cstb'
#define kAudioDevicePropertyDeviceCanBeDefaultDevice 'dflt'
#define kAudioDevicePropertyDeviceCanBeDefaultSystemDevice 'sflt'
#define kAudioDevicePropertyDeviceIsAlive 'livn'
#define kAudioDevicePropertyDeviceIsRunning 'goin'
#define kAudioDevicePropertyDeviceUID 'uid '
#define kAudioDevicePropertyIsHidden 'hidn'
#define kAudioDevicePropertyLatency 'ltnc'
#define kAudioDevicePropertyModelUID 'muid'
#define kAudioDevicePropertyNominalSampleRate 'nsrt'
#define kAudioDevicePropertyPreferredChannelsForStereo 'dch2'
#define kAudioDevicePropertyRelatedDevices 'akin'
#define kAudioDevicePropertySafetyOffset 'saft'
#define kAudioDevicePropertyStreams 'stm#'
#define kAudioDevicePropertyTransportType 'tran'
#define kAudioDevicePropertyZeroTimeStampPeriod 'ring'
#define kAudioDeviceTransportTypeVirtual 'virt'
#define kAudioDeviceUnsupportedFormatError (OSStatus)'!dat'
#define kAudioFormatFlagIsAlignedHigh 16u
#define kAudioFormatFlagIsBigEndian 2u
#define kAudioFormatFlagIsFloat 1u
#define kAudioFormatFlagIsNonMixable 64u
#define kAudioFormatFlagIsPacked 8u
#define kAudioFormatFlagIsSignedInteger 4u
#define kAudioFormatLinearPCM 'lpcm'
#define kAudioHardwareBadObjectError (OSStatus)'!obj'
#define kAudioHardwareBadPropertySizeError (OSStatus)'!siz'
#define kAudioHardwareIllegalOperationError (OSStatus)'nope'
#define kAudioHardwareUnknownPropertyError (OSStatus)'who?'
#define kAudioHardwareUnsupportedOperationError (OSStatus)'unop'
#define kAudioLevelControlClassID 'levl'
#define kAudioLevelControlPropertyConvertDecibelsToScalar 'lcds'
#define kAudioLevelControlPropertyConvertScalarToDecibels 'lcsd'
#define kAudioLevelControlPropertyDecibelRange 'lcdr'
#define kAudioLevelControlPropertyDecibelValue 'lcdv'
#define kAudioLevelControlPropertyScalarValue 'lcsv'
#define kAudioObjectClassID 'aobj'
#define kAudioObjectPlugInObject 1u
#define kAudioObjectPropertyBaseClass 'bcls'
#define kAudioObjectPropertyClass 'clas'
#define kAudioObjectPropertyControlList 'ctrl'
#define kAudioObjectPropertyElementMain 0u
#define kAudioObjectPropertyManufacturer 'lmak'
#define kAudioObjectPropertyName 'lnam'
#define kAudioObjectPropertyOwnedObjects 'ownd'
#define kAudioObjectPropertyOwner 'stdv'
#define kAudioObjectPropertyScopeGlobal 'glob'
#define kAudioObjectPropertyScopeInput 'inpt'
#define kAudioObjectPropertyScopeOutput 'outp'
#define kAudioObjectUnknown 0u
#define kAudioPlugInClassID 'aplg'
#define kAudioPlugInPropertyDeviceList 'dev#'
#define kAudioPlugInPropertyResourceBundle 'rsrc'
#define kAudioPlugInPropertyTranslateUIDToDevice 'uidd'
#define kAudioServerPlugInIOOperationProcessMix 'pmix'
#define kAudioServerPlugInIOOperationWriteMix 'rite'
#define kAudioStreamClassID 'astr'
#define kAudioStreamPropertyAvailablePhysicalFormats 'pfta'
#define kAudioStreamPropertyAvailableVirtualFormats 'sfma'
#define kAudioStreamPropertyDirection 'sdir'
#define kAudioStreamPropertyIsActive 'sact'
#define kAudioStreamPropertyLatency 'ltnc'
#define kAudioStreamPropertyPhysicalFormat 'pft '
#define kAudioStreamPropertyStartingChannel 'schn'
#define kAudioStreamPropertyTerminalType 'term'
#define kAudioStreamPropertyVirtualFormat 'sfmt'
#define kAudioStreamTerminalTypeLine 'line'
#define kAudioVolumeControlClassID 'vlme'

typedef struct { AudioObjectPropertySelector mSelector; AudioObjectPropertyScope mScope; AudioObjectPropertyElement mElement; } AudioObjectPropertyAddress;
typedef struct { Float64 mMinimum, mMaximum; } AudioValueRange;
typedef struct {
    Float64 mSampleRate;
    UInt32 mFormatID, mFormatFlags, mBytesPerPacket, mFramesPerPacket, mBytesPerFrame, mChannelsPerFrame, mBitsPerChannel, mReserved;
} AudioStreamBasicDescription;
typedef struct { AudioStreamBasicDescription mFormat; AudioValueRange mSampleRateRange; } AudioStreamRangedDescription;
typedef struct { int16_t mSubframes, mSubframeDivisor; UInt32 mCounter, mType, mFlags; int16_t mHours, mMinutes, mSeconds, mFrames; } SMPTETime;
typedef struct { Float64 mSampleTime; UInt64 mHostTime; Float64 mRateScalar; UInt64 mWordClockTime; SMPTETime mSMPTETime; UInt32 mFlags, mReserved; } AudioTimeStamp;
typedef struct {
    UInt64 mIOCycleCounter;
    UInt32 mNominalIOBufferFrameSize;
    AudioTimeStamp mCurrentTime, mInputTime, mOutputTime;
    Float64 mMainHostTicksPerFrame, mDeviceHostTicksPerFrame;
} AudioServerPlugInIOCycleInfo;
typedef struct AudioServerPlugInClientInfo AudioServerPlugInClientInfo;

typedef const struct AudioServerPlugInHostInterface *AudioServerPlugInHostRef;
typedef struct AudioServerPlugInHostInterface {
    OSStatus (*PropertiesChanged)(AudioServerPlugInHostRef, AudioObjectID, UInt32, const AudioObjectPropertyAddress *);
    void *CopyFromStorage, *WriteToStorage, *DeleteFromStorage;
    OSStatus (*RequestDeviceConfigurationChange)(AudioServerPlugInHostRef, AudioObjectID, UInt64, void *);
} AudioServerPlugInHostInterface;

typedef struct AudioServerPlugInDriverInterface **AudioServerPlugInDriverRef;
#define DRV AudioServerPlugInDriverRef
#define OBJ AudioObjectID
#define ADDR const AudioObjectPropertyAddress *
#define CYC const AudioServerPlugInIOCycleInfo *
typedef struct AudioServerPlugInDriverInterface {
    void *_reserved;
    HRESULT (*QueryInterface)(void *, REFIID, LPVOID *);
    ULONG (*AddRef)(void *);
    ULONG (*Release)(void *);
    OSStatus (*Initialize)(DRV, AudioServerPlugInHostRef);
    OSStatus (*CreateDevice)(DRV, CFDictionaryRef, const AudioServerPlugInClientInfo *, OBJ *);
    OSStatus (*DestroyDevice)(DRV, OBJ);
    OSStatus (*AddDeviceClient)(DRV, OBJ, const AudioServerPlugInClientInfo *);
    OSStatus (*RemoveDeviceClient)(DRV, OBJ, const AudioServerPlugInClientInfo *);
    OSStatus (*PerformDeviceConfigurationChange)(DRV, OBJ, UInt64, void *);
    OSStatus (*AbortDeviceConfigurationChange)(DRV, OBJ, UInt64, void *);
    Boolean (*HasProperty)(DRV, OBJ, pid_t, ADDR);
    OSStatus (*IsPropertySettable)(DRV, OBJ, pid_t, ADDR, Boolean *);
    OSStatus (*GetPropertyDataSize)(DRV, OBJ, pid_t, ADDR, UInt32, const void *, UInt32 *);
    OSStatus (*GetPropertyData)(DRV, OBJ, pid_t, ADDR, UInt32, const void *, UInt32, UInt32 *, void *);
    OSStatus (*SetPropertyData)(DRV, OBJ, pid_t, ADDR, UInt32, const void *, UInt32, const void *);
    OSStatus (*StartIO)(DRV, OBJ, UInt32);
    OSStatus (*StopIO)(DRV, OBJ, UInt32);
    OSStatus (*GetZeroTimeStamp)(DRV, OBJ, UInt32, Float64 *, UInt64 *, UInt64 *);
    OSStatus (*WillDoIOOperation)(DRV, OBJ, UInt32, UInt32, Boolean *, Boolean *);
    OSStatus (*BeginIOOperation)(DRV, OBJ, UInt32, UInt32, UInt32, CYC);
    OSStatus (*DoIOOperation)(DRV, OBJ, OBJ, UInt32, UInt32, UInt32, CYC, void *, void *);
    OSStatus (*EndIOOperation)(DRV, OBJ, UInt32, UInt32, UInt32, CYC);
} AudioServerPlugInDriverInterface;
#undef DRV
#undef OBJ
#undef ADDR
#undef CYC
#endif
