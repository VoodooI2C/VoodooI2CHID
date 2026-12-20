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
    if (!digitiser.input_mode) {
        ready = false;
        if (ptp_wake_timer && ptp_wake_retries < 10) {
            ptp_wake_retries++;
            ptp_wake_timer->setTimeoutMS(50);
        }
        return;
    }

    ptp_wake_retries = 0;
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
    if (value) {
        digitiser.input_mode->setDataValue(value);
        OSSafeReleaseNULL(value);
    }

    // Verify that the device actually entered Precision Touchpad mode (e.g. after S3 wake).
    if (getElementValue(digitiser.input_mode) != INPUT_MODE_TOUCHPAD) {
        ready = false;
        if (ptp_wake_timer && ptp_wake_retries < 10) {
            ptp_wake_retries++;
            ptp_wake_timer->setTimeoutMS(50);
            return;
        }
    }

    // Some touchpads (e.g. Samsung Galaxy Book3 IMG4100) power up with surface and button
    // reporting off and stay silent in PTP mode until the host turns them on, like Windows and Linux do.
    UInt8 on[] = { 1 };
    if (digitiser.surface_switch) {
        value = OSData::withBytes(on, sizeof(on));
        if (value) {
            digitiser.surface_switch->setDataValue(value);
            OSSafeReleaseNULL(value);
        }
    }
    if (digitiser.button_switch) {
        value = OSData::withBytes(on, sizeof(on));
        if (value) {
            digitiser.button_switch->setDataValue(value);
            OSSafeReleaseNULL(value);
        }
    }
    ready = true;
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::handleInterruptReport(AbsoluteTime timestamp, IOMemoryDescriptor *report, IOHIDReportType report_type, UInt32 report_id) {
    if (!ready)
        return;

    super::handleInterruptReport(timestamp, report, report_type, report_id);
}

bool VoodooI2CPrecisionTouchpadHIDEventDriver::handleStart(IOService* provider) {
    if (!super::handleStart(provider))
        return false;

    if (!digitiser.input_mode) {
        super::handleStop(provider);
        return false;
    }

    IOLog("%s::%s Putting device into Precision Touchpad Mode\n", getName(), name);

    if (IOWorkLoop* wl = getWorkLoop()) {
        ptp_wake_timer = IOTimerEventSource::timerEventSource(
            this,
            OSMemberFunctionCast(IOTimerEventSource::Action, this,
                                 &VoodooI2CPrecisionTouchpadHIDEventDriver::retryEnterPrecisionTouchpadMode));
        if (ptp_wake_timer && wl->addEventSource(ptp_wake_timer) != kIOReturnSuccess) {
            OSSafeReleaseNULL(ptp_wake_timer);
        }
    }

    enterPrecisionTouchpadMode();

    return true;
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::handleStop(IOService* provider) {
    if (ptp_wake_timer) {
        ptp_wake_timer->cancelTimeout();
        if (IOWorkLoop* wl = getWorkLoop()) {
            wl->removeEventSource(ptp_wake_timer);
        }
        OSSafeReleaseNULL(ptp_wake_timer);
    }
    super::handleStop(provider);
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::retryEnterPrecisionTouchpadMode() {
    if (awake && !ready) {
        enterPrecisionTouchpadMode();
    }
}

IOReturn VoodooI2CPrecisionTouchpadHIDEventDriver::parseElements(UInt32) {
    return super::parseElements(kHIDUsage_Dig_TouchPad);
}

IOReturn VoodooI2CPrecisionTouchpadHIDEventDriver::setPowerState(unsigned long whichState, IOService* whatDevice) {
    if (whatDevice != this)
        return kIOReturnInvalid;
    if (!whichState) {
        if (awake) {
            awake = false;
            ready = false;
            if (ptp_wake_timer) {
                ptp_wake_timer->cancelTimeout();
            }
        }
    } else {
        if (!awake) {
            awake = true;
            ptp_wake_retries = 0;
            IOSleep(10);
            enterPrecisionTouchpadMode();
        }
    }
    return kIOPMAckImplied;
}
