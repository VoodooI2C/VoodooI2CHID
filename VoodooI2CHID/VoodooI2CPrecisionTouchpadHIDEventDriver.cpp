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
    if (!ready)
        return;

    // The elements of the touch report keep their last values, so handling any other report
    // here would send the last fingers again, frozen, for as long as the reports arrive.
    if (report_type == kIOHIDReportTypeInput && digitiser.contact_count && !digitiser.styluses->getCount()) {
        if (report_id == digitiser.contact_count->getReportID()) {
            // The count comes straight from the touchpad (8 bits) and the engines trust it: more fingers
            // than there are transducers means a corrupt report, and would run past the engine's buffer.
            if (!digitiser.transducers || digitiser.contact_count->getValue() > digitiser.transducers->getCount()) {
                rejected_reports++;
                setProperty("RejectedReports", rejected_reports, 32);
                return;
            }
            touch_seen = true;
            // Back to a quick repair once the last one has held for a while
            if (mode_retry_ms != MODE_FIRST_RETRY_MS && !mode_pending && timestamp > mode_restored) {
                uint64_t held;
                absolutetime_to_nanoseconds(timestamp - mode_restored, &held);
                if (held > MODE_STABLE_NS)
                    mode_retry_ms = MODE_FIRST_RETRY_MS;
            }
        } else if (mouse_report_id && report_id == mouse_report_id) {
            // Mouse reports mean that the touchpad has left Precision Touchpad mode by itself
            if (awake) {
                releaseTouches(timestamp);
                if (mode_timer && !mode_pending) {
                    mode_pending = true;
                    mode_timer->setTimeoutMS(mode_retry_ms);
                    mode_retry_ms = MODE_RETRY_MS;
                }
            }
            return;
        }
    }

    super::handleInterruptReport(timestamp, report, report_type, report_id);
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::releaseTouches(AbsoluteTime timestamp) {
    if (!touch_seen || !digitiser.transducers)
        return;
    touch_seen = false;

    for (unsigned int i = 0; i < digitiser.transducers->getCount(); i++) {
        VoodooI2CDigitiserTransducer* transducer = OSDynamicCast(VoodooI2CDigitiserTransducer, digitiser.transducers->getObject(i));
        if (transducer) {
            transducer->tip_switch.update(0, timestamp);
            transducer->physical_button.update(0, timestamp);
        }
    }

    VoodooI2CMultitouchEvent event = {};
    event.contact_count = digitiser.current_contact_count;
    event.transducers = digitiser.transducers;
    forwardReport(event, timestamp);
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::restoreMode(OSObject* owner, IOTimerEventSource* timer) {
    if (awake) {
        mode_lost++;
        setProperty("PrecisionModeLost", mode_lost, 32);
        if (mode_lost <= 20)
            IOLog("%s::%s Touchpad left Precision Touchpad mode, restoring it (%u)\n", getName(), name, mode_lost);
        enterPrecisionTouchpadMode();
        clock_get_uptime(&mode_restored);
    }
    mode_pending = false;
}

UInt32 VoodooI2CPrecisionTouchpadHIDEventDriver::findMouseReportIn(OSArray* elements, UInt32 depth) {
    if (!elements || depth > 6)
        return 0;

    for (unsigned int i = 0; i < elements->getCount(); i++) {
        IOHIDElement* element = OSDynamicCast(IOHIDElement, elements->getObject(i));
        if (!element)
            continue;
        if (element->getType() <= kIOHIDElementTypeInput_ScanCodes &&
            element->getUsagePage() == kHIDPage_GenericDesktop && element->getUsage() == kHIDUsage_GD_X &&
            (element->getFlags() & kIOHIDElementFlagsRelativeMask) &&
            element->getReportID() != digitiser.contact_count->getReportID())
            return element->getReportID();
        // The axes are inside the collections (mouse, then pointer)
        if (UInt32 found = findMouseReportIn(element->getChildElements(), depth + 1))
            return found;
    }
    return 0;
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::findMouseReport() {
    if (digitiser.contact_count)
        mouse_report_id = findMouseReportIn(OSDynamicCast(OSArray, hid_device->getProperty(kIOHIDElementKey)), 0);
    setProperty("MouseReportID", mouse_report_id, 32);
    setProperty("PrecisionModeLost", mode_lost, 32);
    setProperty("RejectedReports", rejected_reports, 32);
}

bool VoodooI2CPrecisionTouchpadHIDEventDriver::handleStart(IOService* provider) {
    if (!super::handleStart(provider))
        return false;

    if (!digitiser.input_mode)
        return false;

    IOLog("%s::%s Putting device into Precision Touchpad Mode\n", getName(), name);

    findMouseReport();

    mode_loop = getWorkLoop();
    if (mode_loop) {
        mode_loop->retain();
        mode_timer = IOTimerEventSource::timerEventSource(this, OSMemberFunctionCast(IOTimerEventSource::Action, this, &VoodooI2CPrecisionTouchpadHIDEventDriver::restoreMode));
        if (mode_timer && mode_loop->addEventSource(mode_timer) != kIOReturnSuccess)
            OSSafeReleaseNULL(mode_timer);
    }

    enterPrecisionTouchpadMode();

    return true;
}

void VoodooI2CPrecisionTouchpadHIDEventDriver::handleStop(IOService* provider) {
    ready = false;
    if (mode_timer) {
        mode_timer->cancelTimeout();
        mode_loop->removeEventSource(mode_timer);
        OSSafeReleaseNULL(mode_timer);
    }
    OSSafeReleaseNULL(mode_loop);

    super::handleStop(provider);
}

IOReturn VoodooI2CPrecisionTouchpadHIDEventDriver::parseElements(UInt32) {
    return super::parseElements(kHIDUsage_Dig_TouchPad);
}

IOReturn VoodooI2CPrecisionTouchpadHIDEventDriver::setPowerState(unsigned long whichState, IOService* whatDevice) {
    if (whatDevice != this)
        return kIOReturnInvalid;
    if (!whichState) {
        if (awake)
            awake = false;
    } else {
        if (!awake) {
            IOSleep(10);
            enterPrecisionTouchpadMode();

            awake = true;
        }
    }
    return kIOPMAckImplied;
}
