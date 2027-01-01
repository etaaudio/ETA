/* Bluetooth LE bell: a count, never the song. SPDX-License-Identifier: MIT */
#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>
#include <stdint.h>

static NSString *const kBell = @"6E1D6B0A-52C4-4B0E-9E53-0E7A3C1F2B60";

@interface EtaBell : NSObject <CBPeripheralManagerDelegate>
@property(nonatomic, strong) CBPeripheralManager *manager;
@property(nonatomic, strong) CBMutableCharacteristic *mark;
@property(nonatomic, strong) NSUUID *service;
@property(nonatomic, assign) uint8_t count;
@property(nonatomic, assign) BOOL late;
@property(nonatomic, assign) NSInteger listening;
@end

@implementation EtaBell
- (void)start:(NSUUID *)service {
    self.service = service;
    if (!self.manager) self.manager = [[CBPeripheralManager alloc] initWithDelegate:self queue:dispatch_get_main_queue()];
}
- (void)stop {
    if (self.manager.state == CBManagerStatePoweredOn) {
        [self.manager stopAdvertising];
        [self.manager removeAllServices];
    }
    self.manager = nil;
    self.listening = 0;
}
- (void)ring {
    if (!self.manager || self.listening <= 0) return;
    self.count += 1;
    uint8_t n = self.count;
    NSData *d = [NSData dataWithBytes:&n length:1];
    self.late = ![self.manager updateValue:d forCharacteristic:self.mark onSubscribedCentrals:nil];
}
- (void)peripheralManagerDidUpdateState:(CBPeripheralManager *)m {
    self.listening = 0;
    if (m != self.manager || m.state != CBManagerStatePoweredOn || !self.service) return;
    CBUUID *sid = [CBUUID UUIDWithNSUUID:self.service];
    CBMutableService *s = [[CBMutableService alloc] initWithType:sid primary:YES];
    self.mark = [[CBMutableCharacteristic alloc] initWithType:[CBUUID UUIDWithString:kBell] properties:CBCharacteristicPropertyNotify value:nil permissions:CBAttributePermissionsReadable];
    s.characteristics = @[ self.mark ];
    [m removeAllServices];
    [m addService:s];
    [m startAdvertising:@{ CBAdvertisementDataServiceUUIDsKey: @[ sid ] }];
}
- (void)peripheralManager:(CBPeripheralManager *)m central:(CBCentral *)central didSubscribeToCharacteristic:(CBCharacteristic *)c {
    (void)m; (void)central; (void)c;
    self.listening += 1;
}
- (void)peripheralManager:(CBPeripheralManager *)m central:(CBCentral *)central didUnsubscribeFromCharacteristic:(CBCharacteristic *)c {
    (void)m; (void)central; (void)c;
    if (self.listening > 0) self.listening -= 1;
}
- (void)peripheralManagerIsReadyToUpdateSubscribers:(CBPeripheralManager *)m {
    (void)m;
    if (self.late) [self ring];
}
@end

static EtaBell *bell;

void eta_remote_bell(int on, const char *name)
{
    if (!bell) bell = [EtaBell new];
    if (!on) { [bell stop]; return; }
    if (!name) return;
    NSUUID *u = [[NSUUID alloc] initWithUUIDString:[NSString stringWithUTF8String:name]];
    if (u) [bell start:u];
}

void eta_remote_ring(void)
{
    if (bell) [bell ring];
}
