/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */
/*
 * This file is part of the Collabora Office project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://www.mozilla.org/MPL/2.0/.
 */

#include <comphelper/activationregistry.hxx>

#include <algorithm>
#include <unordered_map>
#include <vector>

#include <sal/log.hxx>
#include <comphelper/solarmutex.hxx>

namespace comphelper
{
struct ActivationRegistry::Impl
{
    struct StoredEntry
    {
        ActivationEntry aEntry;
    };
    std::vector<StoredEntry> aActivations;
    std::unordered_map<OUString, ActivationEntry> aTokens;
    std::function<std::chrono::steady_clock::time_point()> fClock;

    std::chrono::steady_clock::time_point Now() const
    {
        return fClock ? fClock() : std::chrono::steady_clock::now();
    }
};

namespace
{
void AssertSolarMutexHeld()
{
    // Every registry operation creates/moves/destroys entries, and
    // entry destruction releases retained UNO references. That is
    // only safe under the SolarMutex. In contexts without a VCL
    // application instance (some unit tests) there is no SolarMutex
    // to check against; single-threaded test use remains confined.
    SolarMutex* pMutex = SolarMutex::get();
    SAL_WARN_IF(pMutex && !pMutex->IsCurrentThread(), "comphelper.activationregistry",
                "ActivationRegistry operation requires SolarMutex held");
}

bool SameWeakIdentity(cpo::uno::WeakReferenceHelper const& rA, cpo::uno::WeakReferenceHelper const& rB)
{
    // Exact UNO weak-reference protocol: both must resolve non-null,
    // then the resolved underlying identities must be equal.
    css::uno::Reference<css::uno::XInterface> const xA = rA.get();
    css::uno::Reference<css::uno::XInterface> const xB = rB.get();
    return xA.is() && xB.is() && xA.get() == xB.get();
}

bool IsDead(ActivationEntry const& rEntry)
{
    return !rEntry.xModel.get().is() || !rEntry.xController.get().is();
}

bool IsExpired(ActivationEntry const& rEntry, std::chrono::steady_clock::time_point tNow)
{
    return tNow >= rEntry.aExpires;
}
} // namespace

ActivationRegistry::ActivationRegistry()
    : m_pImpl(std::make_unique<Impl>())
{
}

ActivationRegistry::~ActivationRegistry() = default;

ActivationRegistry& ActivationRegistry::GetInstance()
{
    // Intentionally leaked: destroying the store at process teardown
    // could release retained UNO references without the SolarMutex.
    static ActivationRegistry* pInstance = new ActivationRegistry();
    return *pInstance;
}

void ActivationRegistry::SetClockForTest(
    std::function<std::chrono::steady_clock::time_point()> fClock)
{
    GetInstance().m_pImpl->fClock = std::move(fClock);
}

void ActivationRegistry::PurgeExpired()
{
    AssertSolarMutexHeld();
    auto const tNow = m_pImpl->Now();
    auto& rActivations = m_pImpl->aActivations;
    rActivations.erase(std::remove_if(rActivations.begin(), rActivations.end(),
                                      [tNow](Impl::StoredEntry const& rStored) {
                                          return IsExpired(rStored.aEntry, tNow)
                                                 || IsDead(rStored.aEntry);
                                      }),
                       rActivations.end());
    auto& rTokens = m_pImpl->aTokens;
    for (auto aIt = rTokens.begin(); aIt != rTokens.end();)
    {
        if (IsExpired(aIt->second, tNow) || IsDead(aIt->second))
            aIt = rTokens.erase(aIt);
        else
            ++aIt;
    }
}

bool ActivationRegistry::RecordActivation(
    css::uno::Reference<css::uno::XInterface> const& xModel,
    css::uno::Reference<css::uno::XInterface> const& xController, ActivationEntry&& rEntry)
{
    AssertSolarMutexHeld();
    if (!xModel.is() || !xController.is())
        return false;
    PurgeExpired();

    cpo::uno::WeakReferenceHelper const xModelWeak(xModel);
    cpo::uno::WeakReferenceHelper const xControllerWeak(xController);

    rEntry.aExpires = m_pImpl->Now() + std::chrono::seconds(nActivationTtlSeconds);

    auto& rActivations = m_pImpl->aActivations;
    for (auto& rStored : rActivations)
    {
        if (SameWeakIdentity(rStored.aEntry.xModel, xModelWeak)
            && SameWeakIdentity(rStored.aEntry.xController, xControllerWeak))
        {
            // Latest activation wins; the old entry is destroyed here,
            // under the SolarMutex.
            rStored.aEntry = std::move(rEntry);
            return true;
        }
    }
    if (rActivations.size() >= nMaxActivations)
        return false;
    rActivations.push_back(Impl::StoredEntry{ std::move(rEntry) });
    return true;
}

bool ActivationRegistry::TakeActivation(
    css::uno::Reference<css::uno::XInterface> const& xModel,
    css::uno::Reference<css::uno::XInterface> const& xController, ActivationEntry& rOut)
{
    AssertSolarMutexHeld();
    if (!xModel.is() || !xController.is())
        return false;
    PurgeExpired();

    cpo::uno::WeakReferenceHelper const xModelWeak(xModel);
    cpo::uno::WeakReferenceHelper const xControllerWeak(xController);

    auto& rActivations = m_pImpl->aActivations;
    for (auto aIt = rActivations.begin(); aIt != rActivations.end(); ++aIt)
    {
        if (SameWeakIdentity(aIt->aEntry.xModel, xModelWeak)
            && SameWeakIdentity(aIt->aEntry.xController, xControllerWeak))
        {
            rOut = std::move(aIt->aEntry);
            rActivations.erase(aIt);
            return true;
        }
    }
    return false;
}

void ActivationRegistry::ClearActivation(
    css::uno::Reference<css::uno::XInterface> const& xModel,
    css::uno::Reference<css::uno::XInterface> const& xController)
{
    AssertSolarMutexHeld();
    if (!xModel.is() || !xController.is())
        return;
    PurgeExpired();

    cpo::uno::WeakReferenceHelper const xModelWeak(xModel);
    cpo::uno::WeakReferenceHelper const xControllerWeak(xController);

    auto& rActivations = m_pImpl->aActivations;
    rActivations.erase(
        std::remove_if(rActivations.begin(), rActivations.end(),
                       [&xModelWeak, &xControllerWeak](Impl::StoredEntry const& rStored) {
                           return SameWeakIdentity(rStored.aEntry.xModel, xModelWeak)
                                  && SameWeakIdentity(rStored.aEntry.xController,
                                                      xControllerWeak);
                       }),
        rActivations.end());
}

bool ActivationRegistry::StoreToken(OUString const& sTokenId, ActivationEntry&& rEntry)
{
    AssertSolarMutexHeld();
    if (sTokenId.isEmpty())
        return false;
    PurgeExpired();
    if (m_pImpl->aTokens.find(sTokenId) != m_pImpl->aTokens.end())
        return false;
    if (m_pImpl->aTokens.size() >= nMaxTokens)
        return false;
    rEntry.aExpires = m_pImpl->Now() + std::chrono::seconds(nTokenTtlSeconds);
    m_pImpl->aTokens.emplace(sTokenId, std::move(rEntry));
    return true;
}

bool ActivationRegistry::TakeToken(OUString const& sTokenId, ActivationEntry& rOut)
{
    AssertSolarMutexHeld();
    auto& rTokens = m_pImpl->aTokens;
    auto aIt = rTokens.find(sTokenId);
    if (aIt == rTokens.end())
        return false;
    // Single-use: erase first; expiry is then evaluated on the moved
    // entry, whose destruction (on failure) happens here under lock.
    ActivationEntry aEntry = std::move(aIt->second);
    rTokens.erase(aIt);
    PurgeExpired();
    if (IsExpired(aEntry, m_pImpl->Now()))
        return false;
    rOut = std::move(aEntry);
    return true;
}

} // namespace comphelper
