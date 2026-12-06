//
//  VoodooI2CPrecisionTouchpadHIDEventDriver.cpp
//  VoodooI2CHID
//
//  Created by Alexandre on 21/09/2017.
//  Copyright © 2017 Alexandre Daoud. All rights reserved.
//

#include "VoodooI2CPrecisionTouchpadHIDEventDriver.hpp"

#define super VoodooI2CMultitouchHIDEventDriver
OSDefineMetaClassAndStructors(VoodooI2CPrecisionTouchpadHIDEventDriver, VoodooI2CMultitouchHIDEventDriver);

void VoodooI2CPrecisionTouchpadHIDEventDriver::enterPrecisionTouchpadMode() {
    UInt8 inputMode[] = { INPUT_MODE_TOUCHPAD };
    OSData *value;

    // Linux hid-multitouch sets Latency Mode to high (power saving) when the touchpad
    // is closed, which happens at every shutdown, and the touchpad keeps it while it
    // stays powered. Windows and Linux set it back to normal (0) when they start.
    if (digitiser.latency_mode) {
        UInt8 normal[] = { 0 };
        value = OSData::withBytes(normal, sizeof(normal));
        digitiser.latency_mode->setDataValue(value);
        OSSafeReleaseNULL(value);
    }

    // Use setDataValue as it does not check for duplicate writes
    value = OSData::withBytes(inputMode, sizeof(inputMode));
    digitiser.input_mode->setDataValue(value);
    OSSafeReleaseNULL(value);

    // Some touchpads (e.g. Samsung Galaxy Book3 IMG4100) power up with surface and button
    // reporting off and stay silent in PTP mode until the host turns them on, like Windows and Linux do.
    UInt8 on[] = { 1 };
    if (digitiser.surface_switch) {
        value = OSData::withBytes(on, sizeof(on));
        digitiser.surface_switch->setDataValue(value);
        OSSafeReleaseNULL(value);
    }
    if (digitiser.button_switch) {
        value = OSData::withBytes(on, sizeof(on));
        digitiser.button_switch->setDataValue(value);
        OSSafeReleaseNULL(value);
    }
    ready = true;
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::handleInterruptReport(AbsoluteTime timestamp, IOMemoryDescriptor *report, IOHIDReportType report_type, UInt32 report_id) {
    if (!ready || report_type != kIOHIDReportTypeInput)
        return;

    if (digitiser.contact_count) {
        bool id_ok = (report_id == digitiser.contact_count->getReportID());
        if (!id_ok && digitiser.styluses && digitiser.styluses->getCount() > 0 && digitiser.wrappers) {
            VoodooI2CHIDTransducerWrapper* sw = OSDynamicCast(VoodooI2CHIDTransducerWrapper, digitiser.wrappers->getLastObject());
            VoodooI2CDigitiserStylus* st = (sw && sw->transducers) ?
                OSDynamicCast(VoodooI2CDigitiserStylus, sw->transducers->getObject(0)) : nullptr;
            IOHIDElement* el = (st && st->collection && st->collection->getChildElements()) ?
                OSDynamicCast(IOHIDElement, st->collection->getChildElements()->getObject(0)) : nullptr;
            if (el && report_id == el->getReportID())
                id_ok = true;
        }
        if (!id_ok)
            return;
    }

    super::handleInterruptReport(timestamp, report, report_type, report_id);
}

bool VoodooI2CPrecisionTouchpadHIDEventDriver::handleStart(IOService* provider) {
    if (!super::handleStart(provider))
        return false;

    if (!digitiser.input_mode)
        return false;

    IOLog("%s::%s Putting device into Precision Touchpad Mode\n", getName(), name);

    enterPrecisionTouchpadMode();

    return true;
}

IOReturn VoodooI2CPrecisionTouchpadHIDEventDriver::parseElements(UInt32) {
    return super::parseElements(kHIDUsage_Dig_TouchPad);
}

IOReturn VoodooI2CPrecisionTouchpadHIDEventDriver::setPowerState(unsigned long whichState, IOService* whatDevice) {
    if (whatDevice != this)
        return kIOReturnInvalid;
    if (!whichState) {
        if (awake) {
            AbsoluteTime now_ts;
            clock_get_uptime(&now_ts);
            releaseActiveTouches(now_ts);
            awake = false;
        }
    } else {
        if (!awake) {
            IOSleep(10);
            enterPrecisionTouchpadMode();

            awake = true;
        }
    }
    return kIOPMAckImplied;
}
