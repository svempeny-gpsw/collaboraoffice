/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: 4; c-basic-offset: 4 -*- */
/*
 * This file is part of the Collabora Office project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#include <comphelper/activationregistry.hxx>

#include <cppunit/TestAssert.h>
#include <cppunit/TestFixture.h>
#include <cppunit/extensions/HelperMacros.h>
#include <cppunit/plugin/TestPlugIn.h>

#include <com/sun/star/uno/XInterface.hpp>
#include <cppuhelper/weak.hxx>
#include <cppuhelper/weakref.hxx>

#include <chrono>
#include <memory>
#include <vector>

namespace
{
// Minimal XWeak object used as fake model / controller / witness. Distinct
// instances give distinct identities; lifetime is held by the test.
class FakeWeak : public cppu::OWeakObject
{
};

// Witness liveness/identity fixture.
struct FakePin
{
    css::uno::Reference<css::uno::XInterface> xWitness;
    bool bAlive = true;
};

std::shared_ptr<FakePin> MakePin(css::uno::Reference<css::uno::XInterface> const& xWitness)
{
    auto pPin = std::make_shared<FakePin>();
    pPin->xWitness = xWitness;
    return pPin;
}

using css::uno::Reference;
using css::uno::XInterface;

comphelper::ActivationEntry MakeEntry(Reference<XInterface> const& xModel,
                                      Reference<XInterface> const& xController,
                                      std::shared_ptr<FakePin> const& pPin)
{
    comphelper::ActivationEntry aEntry;
    aEntry.xModel = cpo::uno::WeakReferenceHelper(xModel);
    aEntry.xController = cpo::uno::WeakReferenceHelper(xController);
    aEntry.xWitness = pPin->xWitness;
    aEntry.xPin = pPin;
    aEntry.fIsAlive = [pPin]() { return pPin->bAlive; };
    aEntry.fIsSameObject = [pPin](Reference<XInterface> const& xCandidate) {
        return xCandidate.is() && xCandidate.get() == pPin->xWitness.get();
    };
    return aEntry;
}

class ActivationRegistryTest : public CppUnit::TestFixture
{
public:
    CPPUNIT_TEST_SUITE(ActivationRegistryTest);
    CPPUNIT_TEST(testRecordMintConsume);
    CPPUNIT_TEST(testOverwriteLatestWins);
    CPPUNIT_TEST(testReleaseClears);
    CPPUNIT_TEST(testMintWithoutActivationRefused);
    CPPUNIT_TEST(testCrossModelRejected);
    CPPUNIT_TEST(testCrossControllerRejected);
    CPPUNIT_TEST(testExpiryStampedByRegistry);
    CPPUNIT_TEST(testTokenSingleUseAndMissing);
    CPPUNIT_TEST(testNullRefsRefused);
    CPPUNIT_TEST(testCapacityBounded);
    CPPUNIT_TEST(testExpiredActivationRejectedAndReleased);
    CPPUNIT_TEST(testExpiredTokenRejected);
    CPPUNIT_TEST(testDocumentCloseCleanup);
    CPPUNIT_TEST_SUITE_END();

private:
    comphelper::ActivationRegistry& Reg() { return comphelper::ActivationRegistry::GetInstance(); }

    // Mirror the init.cxx mint flow: move activation out, then store it
    // under a fresh token id (StoreToken stamps the token TTL).
    bool Mint(Reference<XInterface> const& xModel, Reference<XInterface> const& xController,
              OUString const& sTokenId)
    {
        comphelper::ActivationEntry aEntry;
        if (!Reg().TakeActivation(xModel, xController, aEntry))
            return false;
        return Reg().StoreToken(sTokenId, std::move(aEntry));
    }

    // Registry is a leaked singleton: every test uses fresh model/controller
    // objects so state never leaks between tests.
    void testRecordMintConsume()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));

        CPPUNIT_ASSERT(Mint(xModel, xController, "t-record-consume"));

        // Mint moved the activation out: a second take finds nothing.
        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xModel, xController, aEntry));

        CPPUNIT_ASSERT(Reg().TakeToken("t-record-consume", aEntry));
        CPPUNIT_ASSERT(aEntry.xWitness.get() == xWitness.get());
        CPPUNIT_ASSERT(aEntry.fIsAlive());
        CPPUNIT_ASSERT(aEntry.fIsSameObject(aEntry.xWitness));

        // Single-use: the consumed token cannot be taken again.
        comphelper::ActivationEntry aAgain;
        CPPUNIT_ASSERT(!Reg().TakeToken("t-record-consume", aAgain));
    }

    void testOverwriteLatestWins()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitnessA(new FakeWeak);
        Reference<XInterface> xWitnessB(new FakeWeak);
        auto pPinA = MakePin(xWitnessA);
        auto pPinB = MakePin(xWitnessB);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPinA)));
        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPinB)));

        CPPUNIT_ASSERT(Mint(xModel, xController, "t-overwrite"));

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(Reg().TakeToken("t-overwrite", aEntry));
        CPPUNIT_ASSERT(aEntry.xWitness.get() == xWitnessB.get());
        CPPUNIT_ASSERT(!aEntry.fIsSameObject(xWitnessA));
    }

    void testReleaseClears()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));
        Reg().ClearActivation(xModel, xController);

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xModel, xController, aEntry));
    }

    void testMintWithoutActivationRefused()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xModel, xController, aEntry));
    }

    void testCrossModelRejected()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xOtherModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xOtherModel, xController, aEntry));

        // The original pair still resolves (failed take for a different key
        // must not disturb the stored activation).
        CPPUNIT_ASSERT(Reg().TakeActivation(xModel, xController, aEntry));
    }

    void testCrossControllerRejected()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xOtherController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xModel, xOtherController, aEntry));
        CPPUNIT_ASSERT(Reg().TakeActivation(xModel, xController, aEntry));
    }

    void testExpiryStampedByRegistry()
    {
        // RecordActivation stamps now + nActivationTtlSeconds and
        // StoreToken stamps now + nTokenTtlSeconds, regardless of any
        // caller-supplied aExpires (callers leave it default).
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));

        auto const aBefore = std::chrono::steady_clock::now();
        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(Reg().TakeActivation(xModel, xController, aEntry));
        auto const aAfter = std::chrono::steady_clock::now();
        CPPUNIT_ASSERT(aEntry.aExpires >= aBefore + std::chrono::seconds(
                                                      comphelper::ActivationRegistry::nActivationTtlSeconds - 1));
        CPPUNIT_ASSERT(aEntry.aExpires <= aAfter + std::chrono::seconds(
                                                     comphelper::ActivationRegistry::nActivationTtlSeconds + 1));

        CPPUNIT_ASSERT(Reg().StoreToken("t-expiry-stamp", std::move(aEntry)));
        comphelper::ActivationEntry aTokenEntry;
        CPPUNIT_ASSERT(Reg().TakeToken("t-expiry-stamp", aTokenEntry));
        CPPUNIT_ASSERT(aTokenEntry.aExpires >= aBefore + std::chrono::seconds(
                                                            comphelper::ActivationRegistry::nTokenTtlSeconds - 1));
        CPPUNIT_ASSERT(aTokenEntry.aExpires <= aAfter + std::chrono::seconds(
                                                           comphelper::ActivationRegistry::nTokenTtlSeconds + 1));
    }

    void testTokenSingleUseAndMissing()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);

        // Missing token.
        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeToken("t-never-stored", aEntry));

        // Duplicate token id refused while the first is live.
        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));
        CPPUNIT_ASSERT(Mint(xModel, xController, "t-dupe"));
        CPPUNIT_ASSERT(!Reg().StoreToken("t-dupe", MakeEntry(xModel, xController, pPin)));
        CPPUNIT_ASSERT(Reg().TakeToken("t-dupe", aEntry));
        CPPUNIT_ASSERT(!Reg().TakeToken("t-dupe", aEntry));
    }

    void testNullRefsRefused()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);
        Reference<XInterface> xNull;

        CPPUNIT_ASSERT(!Reg().RecordActivation(xNull, xController, MakeEntry(xModel, xController, pPin)));
        CPPUNIT_ASSERT(!Reg().RecordActivation(xModel, xNull, MakeEntry(xModel, xController, pPin)));

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xNull, xController, aEntry));
        CPPUNIT_ASSERT(!Reg().TakeActivation(xModel, xNull, aEntry));

        CPPUNIT_ASSERT(!Reg().StoreToken("", MakeEntry(xModel, xController, pPin)));
    }

    void testCapacityBounded()
    {
        // Fill the activation table with live entries under a dedicated
        // model until recording is refused (bound: nMaxActivations).
        // Residue from other tests only makes the refusal come sooner.
        Reference<XInterface> xModel(new FakeWeak);
        std::vector<Reference<XInterface>> aControllers;
        std::vector<std::shared_ptr<FakePin>> aPins;
        bool bRefused = false;
        Reference<XInterface> xFirstController;

        for (sal_Int32 i = 0; i < 80 && !bRefused; ++i)
        {
            Reference<XInterface> xController(new FakeWeak);
            Reference<XInterface> xWitness(new FakeWeak);
            auto pPin = MakePin(xWitness);
            if (Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)))
            {
                if (aControllers.empty())
                    xFirstController = xController;
                aControllers.push_back(xController);
                aPins.push_back(pPin);
            }
            else
            {
                bRefused = true;
            }
        }
        CPPUNIT_ASSERT(bRefused);
        CPPUNIT_ASSERT(!aControllers.empty());

        // Freeing one live entry makes room again (no silent eviction:
        // the slot is reusable only after an explicit clear).
        Reg().ClearActivation(xModel, xFirstController);
        Reference<XInterface> xNewController(new FakeWeak);
        Reference<XInterface> xNewWitness(new FakeWeak);
        auto pNewPin = MakePin(xNewWitness);
        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xNewController,
                                              MakeEntry(xModel, xNewController, pNewPin)));

        // Clean up so later tests start from an empty table.
        for (auto const& xController : aControllers)
            Reg().ClearActivation(xModel, xController);
        Reg().ClearActivation(xModel, xNewController);
    }

    // RAII fake-clock fixture: restores the real clock on destruction
    // so a failure mid-test cannot poison later tests.
    struct FakeClock
    {
        std::chrono::steady_clock::time_point tNow = std::chrono::steady_clock::now();
        FakeClock()
        {
            comphelper::ActivationRegistry::SetClockForTest([this]() { return tNow; });
        }
        ~FakeClock()
        {
            comphelper::ActivationRegistry::SetClockForTest(nullptr);
        }
        void Advance(sal_Int32 nSeconds) { tNow += std::chrono::seconds(nSeconds); }
    };

    void testExpiredActivationRejectedAndReleased()
    {
        FakeClock aClock;
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);
        std::weak_ptr<FakePin> xPinWeak(pPin);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));
        pPin.reset();
        CPPUNIT_ASSERT(!xPinWeak.expired());

        aClock.Advance(comphelper::ActivationRegistry::nActivationTtlSeconds + 1);
        Reg().PurgeExpired();
        CPPUNIT_ASSERT(xPinWeak.expired());

        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xModel, xController, aEntry));
    }

    void testExpiredTokenRejected()
    {
        FakeClock aClock;
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);
        std::weak_ptr<FakePin> xPinWeak(pPin);

        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, MakeEntry(xModel, xController, pPin)));
        CPPUNIT_ASSERT(Mint(xModel, xController, "t-expired-token"));

        aClock.Advance(comphelper::ActivationRegistry::nTokenTtlSeconds + 1);
        comphelper::ActivationEntry aEntry;
        CPPUNIT_ASSERT(!Reg().TakeToken("t-expired-token", aEntry));
        // Consumed on failure: still gone, and the retained pin is released.
        CPPUNIT_ASSERT(!Reg().TakeToken("t-expired-token", aEntry));
        pPin.reset();
        CPPUNIT_ASSERT(xPinWeak.expired());
    }

    void testDocumentCloseCleanup()
    {
        Reference<XInterface> xModel(new FakeWeak);
        Reference<XInterface> xController(new FakeWeak);
        Reference<XInterface> xWitness(new FakeWeak);
        auto pPin = MakePin(xWitness);
        std::weak_ptr<FakePin> xPinWeak(pPin);
        sal_Int32 nAliveCalls = 0;

        comphelper::ActivationEntry aEntry = MakeEntry(xModel, xController, pPin);
        aEntry.fIsAlive = [pPin, &nAliveCalls]() {
            ++nAliveCalls;
            return pPin->bAlive;
        };
        CPPUNIT_ASSERT(Reg().RecordActivation(xModel, xController, std::move(aEntry)));
        aEntry = comphelper::ActivationEntry{}; // drop moved-from leftovers
        pPin.reset();

        // Simulate document+view destruction: drop every strong ref.
        // The registry holds weak refs only, so the objects die now.
        xModel.clear();
        xController.clear();
        xWitness.clear();

        Reg().PurgeExpired();
        CPPUNIT_ASSERT(xPinWeak.expired());
        // No callback may be invoked for a closed document during purge.
        CPPUNIT_ASSERT_EQUAL(sal_Int32(0), nAliveCalls);

        Reference<XInterface> xNewModel(new FakeWeak);
        Reference<XInterface> xNewController(new FakeWeak);
        comphelper::ActivationEntry aOut;
        CPPUNIT_ASSERT(!Reg().TakeActivation(xNewModel, xNewController, aOut));
    }
};

CPPUNIT_TEST_SUITE_REGISTRATION(ActivationRegistryTest);

} // namespace

CPPUNIT_PLUGIN_IMPLEMENT();

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
