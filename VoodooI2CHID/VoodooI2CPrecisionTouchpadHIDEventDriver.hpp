//
//  VoodooI2CPrecisionTouchpadHIDEventDriver.hpp
//  VoodooI2CHID
//
//  Created by Alexandre on 21/09/2017.
//  Copyright © 2017 Alexandre Daoud. All rights reserved.
//

#ifndef VoodooI2CPrecisionTouchpadHIDEventDriver_hpp
#define VoodooI2CPrecisionTouchpadHIDEventDriver_hpp

#include <IOKit/IOLib.h>
#include <libkern/version.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IOService.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <kern/clock.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>

#include "VoodooI2CMultitouchHIDEventDriver.hpp"

#define kHIDUsage_Dig_Surface_Switch 0x57
#define kHIDUsage_Dig_Button_Switch 0x58

#define INPUT_MODE_MOUSE 0x00
#define INPUT_MODE_TOUCHPAD 0x03

#define MODE_FIRST_RETRY_MS 10
#define MODE_RETRY_MS 500
#define MODE_STABLE_NS 2000000000ULL

#define CATALINA_MAJOR_VERSION 19 // Darwin major version for Catalina

typedef struct __attribute__((__packed__)) {
     UInt8 reportID;
     UInt8 value;
     UInt8 reserved;
 } VoodooI2CPrecisionTouchpadFeatureReport;

/* Implements an HID Event Driver for Precision Touchpad devices as specified by Microsoft's protocol in the following document: https://docs.microsoft.com/en-us/windows-hardware/design/component-guidelines/precision-touchpad-devices
 *
 * The members of this class are responsible for instructing a Precision Touchpad device to enter Touchpad mode.
 */

class EXPORT VoodooI2CPrecisionTouchpadHIDEventDriver : public VoodooI2CMultitouchHIDEventDriver {
  OSDeclareDefaultStructors(VoodooI2CPrecisionTouchpadHIDEventDriver);

 public:
    /* @inherit */
    
    void handleInterruptReport(AbsoluteTime timestamp, IOMemoryDescriptor *report, IOHIDReportType report_type, UInt32 report_id) override;

    /* @inherit */

    bool handleStart(IOService* provider) override;

    /* @inherit */
    IOReturn setPowerState(unsigned long whichState, IOService* whatDevice) override;

 protected:
    
    /*
     * Overriden to only check for kHIDUsage_Dig_TouchPad
     */
    IOReturn parseElements(UInt32) override;
    /* @inherit */
    void handleStop(IOService* provider) override;

 private:
    bool ready = false;
    bool touch_seen = false;            // a touch report arrived after the last release
    bool mode_pending = false;
    UInt32 mouse_report_id = 0;         // report sent only when not in Precision Touchpad mode
    UInt32 mode_lost = 0;
    UInt32 mode_retry_ms = MODE_FIRST_RETRY_MS; // the first restore is immediate, the next ones are spaced
    AbsoluteTime mode_restored = 0;     // when the mode was last restored
    UInt32 rejected_reports = 0;        // touch reports with an impossible number of fingers
    IOWorkLoop* mode_loop = NULL;
    IOTimerEventSource* mode_timer = NULL;

    /* Ends the touches that were in progress when the touchpad changed mode */
    void releaseTouches(AbsoluteTime timestamp);

    /* Puts the touchpad back into Precision Touchpad mode */
    void restoreMode(OSObject* owner, IOTimerEventSource* timer);

    /* Finds the report ID of the mouse collection, if there is one */
    void findMouseReport();
    UInt32 findMouseReportIn(OSArray* elements, UInt32 depth);

    /* Sends a report to the device to instruct it to enter Touchpad mode */
    void enterPrecisionTouchpadMode();
};


#endif /* VoodooI2CPrecisionTouchpadHIDEventDriver_hpp */
