DefinitionBlock ("", "SSDT", 2, "RONE", "R1TS544", 1)
{
    External (\_SB.PEP0, DeviceObj)
    External (\_SB.IC15, DeviceObj)
    Scope (\_SB)
    {
        Device (RT54)
        {
            Name (_HID, "RONE0544")
            Name (_UID, One)
            Name (_DEP, Package () { \_SB.PEP0, \_SB.IC15 })
            Name (_CRS, ResourceTemplate ()
            {
                I2cSerialBusV2 (0x0010, ControllerInitiated, 400000,
                    AddressingMode7Bit, "\\_SB.IC15", 0x00,
                    ResourceConsumer, , Exclusive, )
            })
        }
    }
}
