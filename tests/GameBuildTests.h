#pragma once

namespace GameBuildTests
{
static void Check()
{
    using namespace GameBuild;
    assert(Select(0x535a000, 0x58bef6d2));
    assert(ImageSize() == 0x535a000 && Rva(0x3d02f0) == 0x3d02f0);
    assert(Select(0x5252000, 0x58bf0020));
    assert(ImageSize() == 0x5252000);
    assert(Rva(0x3d02f0) == 0x3cdd30);
    assert(Rva(0x455c80) == 0x452600);
    assert(Rva(0x1b44a0) == 0x1b2f40 && Rva(0x74f2e2) == 0x74b3e2);
    assert(Rva(0x15ae270) == 0x15b04c0 && Rva(0x15af63b) == 0x15b188b);
    assert(Rva(0x2c98a40) == 0x2c9aa40);
    assert(Rva(0x17378b0) == 0x1744010);
    assert(Rva(0x8c1f10) == 0x7177b0);
    assert(Rva(0x20665d0) == 0x20685e0 && Rva(0xa57440) == 0xa59bc0 && Rva(0x2097be0) == 0x2099e00);
    assert(Rva(0xe54cb0) == 0xe558f0 && Rva(0x16f9dbe) == 0x16fcd3e && Rva(0x26da580) == 0x26dc580);
    assert(Rva(0xb75940) == 0xb77280 && Rva(0xb74b53) == 0xb76453 && Rva(0xb8b302) == 0xb8c742);
    assert(Rva(0xb74b95) == 0xb76495 && Rva(0xb8b344) == 0xb8c784);
    assert(Rva(0x20d7e00) == 0x20d9cf0 && Rva(0x2114460) == 0x2116540 && Rva(0x2117610) == 0x21196f0);
    assert(Rva(0x20d9820) == 0x20db710 && Rva(0x2105b90) == 0x2107f10);
    assert(Rva(0x203f908) == 0x20dc6e8);
    assert(Rva(0x773d10) == 0x772070 && Rva(0x7a950) == 0x7aa10);
    assert(Rva(0x1738eb0) == 0x173b930 && Rva(0x16bf1d0) == 0x16c2350);
    assert(Rva(0x2100df0) == 0x21030a0 && Rva(0x20865a0) == 0x2088620);
    assert(Rva(0x2085a60) == 0x2087ae0 && Rva(0x20a61e0) == 0x20a83e0);
    assert(Rva(0x76ad50) == 0x769010);
    assert(Rva(0x5615b0) == 0x55c3d0 && Rva(0x566569) == 0x561259);
    assert(Rva(0x5665aa) == 0x56129a && Rva(0x5665b1) == 0x5612a1);
    assert(Rva(0x2484efc) == 0x24871f8);
    assert(Rva(0x98e835) == 0x990855 && Rva(0x98e83d) == 0x99085d);
    assert(Rva(0x98e7f0) == 0x990810);
    assert(Rva(0x98e81c) == 0x99083c && Rva(0x240ec34) == 0x2410e5c);
    assert(Rva(0x16d61c1) == 0x16d92d1 && Rva(0x168338c) == 0x168676c);
    assert(Rva(0x35606b0) == 0x35627f0);
    assert(Rva(0x231193) == 0x230333 && Rva(0x23119c) == 0x23033c);
    assert(Rva(0x230a50) == 0x22fbf0 && Rva(0x22f6d2) == 0x22e872);
    assert(Rva(0x230abb) == 0x22fc5b && Rva(0x231248) == 0x2303e8);
    assert(Rva(0x3f9f90) == 0x3f7670 && Rva(0x3f9f98) == 0x3f7678);
    assert(Rva(0xdc64f4) == 0xdc75c4 && Rva(0x2484f5c) == 0x2487258);
    assert(Rva(0x19efb3) == 0x19e123 && Rva(0x19f01c) == 0x19e18c);
    assert(Rva(0x19ed25) == 0x19de95 && Rva(0x1ae288) == 0x1ad328);
    assert(Rva(0x242f070) == 0x241f630 && Rva(0x2485090) == 0x2487388);
    assert(Rva(0x240ec30) == 0x2410e58 && Rva(0x2485178) == 0x2487478);
    assert(Rva(0xf7c1bd - 5) == 0xf7da9d - 5);
    // Task gate, mapped-write probe and the CPU surface, NOS-tail and tyre-particle sites all
    // have Steam addresses (2026-11-09); the hashed task-gate ranges use their Steam hashes.
    {
        namespace Gate = IntegratedController::TaskGate::Pacing;
        namespace Probe = IntegratedController::MappedWriteProbe;
        const auto mapped = [](uintptr_t site) { const uintptr_t rva = Rva(site); assert(rva && Canonical(rva) == site); };
        for (const uintptr_t site : {Gate::SkillCallbackRva, Gate::NetworkBatchRva, Gate::Elapsed::StepGetterRva,
                 Gate::Elapsed::UiInput::MouseTableRva, Gate::PermutationLookup::LookupRva, Gate::PermutationLookup::KeyRva,
                 Gate::PermutationLookup::LastKeyRva, Gate::PermutationLookup::LastValueRva, uintptr_t(0x2cb47d),
                 uintptr_t(0x2cb484), uintptr_t(0x760754), uintptr_t(0x76075b), uintptr_t(0xf8167), uintptr_t(0xf8177),
                 uintptr_t(0x4e5d87), uintptr_t(0x4e5da2),
                 uintptr_t(0xf79b0), uintptr_t(0xf7530), Probe::SiteGuardRva, Probe::SiteReturnRva, uintptr_t(0x166b810),
                 uintptr_t(0x16585a0), uintptr_t(0x170ea06), uintptr_t(0x170eef0), uintptr_t(0x1604600)})
            mapped(site);
        for (const auto& task : IntegratedController::TaskGate::tasks) mapped(task.callbackRva);
        for (const auto& task : Gate::Elapsed::stepTasks) mapped(task.callbackRva);
        for (const auto& range : Gate::Elapsed::UiInput::Code)
        {
            mapped(range.rva);
            assert(Gate::Elapsed::UiInput::BuildHash(range.hash, range.steamHash) == range.steamHash);
        }
        assert(Rva(Gate::NetworkBatchRva) == 0x892c70 && Rva(Gate::Elapsed::UiInput::MouseTableRva) == 0x266f8a0);
        assert(Rva(Gate::PermutationLookup::LastKeyRva) == 0x3562040 && Rva(0xf79b0) == 0xf7690 && Rva(0xf7530) == 0xf7210);
        // The icon code's ownership call: the same guard bytes except the call's displacement.
        assert(Rva(0x4e5d87) == 0x4e0907 && Rva(0x4e5da2) == 0x4e0922);
        const uint8_t* iconGuard = Signature(0x4e5d87, Gate::IconAddOnCode, sizeof(Gate::IconAddOnCode));
        assert(iconGuard != Gate::IconAddOnCode && !memcmp(iconGuard, Gate::IconAddOnCode, 28) && iconGuard[28] == 0x69);
        // The protection pass call: the same guard bytes except the call's displacement.
        for (const uintptr_t site : {Gate::ProtectionGuardRva, Gate::ProtectionCallRva, Gate::ProtectionPassRva}) mapped(site);
        assert(Rva(Gate::ProtectionGuardRva) == 0xf7b6f && Rva(Gate::ProtectionCallRva) == 0xf7b79 &&
               Rva(Gate::ProtectionPassRva) == 0xbc530);
        const uint8_t* passGuard = Signature(Gate::ProtectionGuardRva, Gate::ProtectionCode, sizeof(Gate::ProtectionCode));
        assert(passGuard != Gate::ProtectionCode && !memcmp(passGuard, Gate::ProtectionCode, 11) &&
               !memcmp(passGuard + 15, Gate::ProtectionCode + 15, sizeof(Gate::ProtectionCode) - 15));
        int32_t passCall = 0;
        memcpy(&passCall, passGuard + 11, sizeof(passCall));
        assert(0xf7b79 + 5 + passCall == 0xbc530);
        // The store service's update: the protector's jump into its VM, with Steam's own target.
        namespace Step = Gate::Elapsed;
        assert(Rva(0x343670) == 0x341290);
        const uint8_t* marketStub = Signature(0x343670, Step::MarketplaceCode, sizeof(Step::MarketplaceCode));
        static constexpr uint8_t SteamMarketStub[] = {0xe9, 0x49, 0x7a, 0x94, 0x04};
        assert(marketStub != Step::MarketplaceCode && !memcmp(marketStub, SteamMarketStub, sizeof(SteamMarketStub)));
        // The probe guard differs only in the protector stub's pushed register and its call.
        const uint8_t* steamGuard = Signature(Probe::SiteGuardRva, Probe::SiteGuardCode, sizeof(Probe::SiteGuardCode));
        assert(steamGuard != Probe::SiteGuardCode && steamGuard[17] == 0x57 && !memcmp(steamGuard, Probe::SiteGuardCode, 17));
    }
    assert(!Select(0x5252000, 0x58bf0021));
    assert(!Select(0x5253000, 0x58bf0020));
    assert(ImageSize() == 0x5252000); // Failed probes cannot change a selected profile.
    assert(Rva(0xdeadbeef) == 0);
    assert(At(0x140000000, 0xdeadbeef) == 0);
    const uintptr_t image = 0x140000000, stub = image + 0x6000000;
    const auto checkResume = [&](const std::vector<uint8_t>& bytes, uintptr_t canonicalResume)
    {
        assert(bytes.size() >= 5 && bytes[bytes.size() - 5] == 0xe9);
        int32_t displacement = 0;
        memcpy(&displacement, bytes.data() + bytes.size() - 4, sizeof(displacement));
        assert(stub + bytes.size() + displacement == At(image, canonicalResume));
    };
    checkResume(IntegratedController::BuildCpuTransformSourceStub(stub, image), 0x169f2dc);
    checkResume(IntegratedController::BuildCpuPaletteSourceStub(stub, image), 0x16a3f9c);
    checkResume(IntegratedController::BuildCameraPacketStub(stub, image), 0x3d055d);
    uintptr_t last = 0;
    for (const auto& pair : addresses)
    {
        assert(pair.canonical > last);
        assert(Rva(pair.canonical) == pair.alternate);
        assert(Canonical(pair.alternate) == pair.canonical);
        last = pair.canonical;
    }
    bool changedCall = false;
    for (const auto& signature : signatures)
    {
        assert(Matches(signature.canonical, signature.alternate, signature.original, signature.size));
        uint8_t corrupt[sizeof(signature.alternate)];
        memcpy(corrupt, signature.alternate, sizeof(corrupt));
        corrupt[0] ^= 1;
        assert(!Matches(signature.canonical, corrupt, signature.original, signature.size));
        if (signature.canonical == 0xf7c1bd - 5)
        {
            assert(signature.original[0] == 0xe8 && signature.alternate[0] == 0xe8);
            assert(memcmp(signature.original, signature.alternate, 5));
            changedCall = true;
        }
    }
    assert(changedCall);
    // The rest of the production regression suite exercises the original layout.
    assert(Select(0x535a000, 0x58bef6d2));
    for (const auto& signature : signatures)
        assert(Matches(signature.canonical, signature.original, signature.original, signature.size));
}
}
