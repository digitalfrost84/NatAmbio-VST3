#include "Telemetry/NatAmbioTelemetry.h"

#include <cstdint>
#include <iostream>

int main()
{
    namespace telemetry = natambio::telemetry;

    static_assert(sizeof(telemetry::SharedState) == 80);
    static_assert(telemetry::kMagic == 0x4E41544Du);
    static_assert(telemetry::kAbiVersion == 2);

    static_assert(sizeof(telemetry::LiveStereoState) == 352);
    static_assert(telemetry::kLiveStereoMagic == 0x4E41564Cu);
    static_assert(telemetry::kLiveStereoAbiVersion == 5);
    static_assert(telemetry::kLiveSpectrumBandCount == 32);

    static_assert(sizeof(telemetry::NaePcaState) == 96);
    static_assert(telemetry::kNaePcaMagic == 0x4E415650u);
    static_assert(telemetry::kNaePcaAbiVersion == 3);

    static_assert(sizeof(telemetry::WriterLeaseState) == 64);
    static_assert(telemetry::kWriterLeaseMagic == 0x4E41574Cu);
    static_assert(telemetry::kWriterLeaseAbiVersion == 2);

    static_assert(sizeof(telemetry::WriterDirectorySlot) == 80);
    static_assert(sizeof(telemetry::WriterDirectoryState) == 656);
    static_assert(telemetry::kWriterDirectoryMagic == 0x4E415744u);
    static_assert(telemetry::kWriterDirectoryAbiVersion == 2);
    static_assert(telemetry::kWriterDirectorySlots == 8);

    std::cout << "PASS: all NatAmbio telemetry ABI constants and layouts\n";
    return 0;
}
