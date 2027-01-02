#import <CoreBluetooth/CoreBluetooth.h>
#import <IOKit/IOKitLib.h>
#import <mach/mach.h>

@interface Watch : NSObject <CBCentralManagerDelegate>
@end
@implementation Watch
- (void)centralManagerDidUpdateState:(CBCentralManager *)m { printf("central state %ld\n", (long)m.state), fflush(stdout); }
@end

int main(void)
{
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOBluetoothHCIController"));
    io_connect_t port = 0;
    printf("service %x open %x\n", s, IOServiceOpen(s, mach_task_self(), 0, &port));
    for (uint32_t type = 0xFE; port && type <= 0xFF; type++) {
        mach_vm_address_t at = 0;
        mach_vm_size_t size = 0;
        kern_return_t err = IOConnectMapMemory64(port, type, mach_task_self(), &at, &size, kIOMapAnywhere);
        printf("memory %x: %x size %llu", type, err, size);
        for (int i = 0; !err && i < 8; i++) printf(" %x", ((uint32_t *)at)[i]);
        printf("\n");
    }
    fflush(stdout);
    Watch *w = [Watch new];
    dispatch_queue_t q = dispatch_queue_create("w", nullptr);
    CBCentralManager *m = [[CBCentralManager alloc] initWithDelegate:w queue:q options:@{CBCentralManagerOptionShowPowerAlertKey: @NO}];
    sleep(5);
    printf("final state %ld\n", (long)m.state);
}
