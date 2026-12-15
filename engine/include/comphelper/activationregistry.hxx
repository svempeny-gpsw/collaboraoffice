/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */
/*
 * This file is part of the Collabora Office project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://www.mozilla.org/MPL/2.0/.
 *
 * The Initial Developer of the Original Code is
 *
 * Copyright (C) 2025 Collabora Productivity Ltd
 *
 * All Rights Reserved.
 *
 * Contributor(s):
 *
 * Initial Developer: Collabora Productivity Ltd
 *
 * Alternatively, you may redistribute this program and/or modify it under
 * the terms of Mozilla Public License v2 only, as published by the Open
 * Foundation, Inc.
 */

#pragma once

#include <sal/config.h>

#include <chrono>
#include <functional>
#include <memory>

#include <com/sun/star/uno/XInterface.hpp>
#include <comphelper/comphelperdllapi.h>
#include <cppuhelper/weakref.hxx>
#include <rtl/ustring.hxx>

namespace comphelper
{
/** Lifetime-safe identity witness for one Navigator-activated target.
 *
 * The entry is deliberately UNO-only: comphelper must not depend on
 * Writer/Impress internals. Callers in those modules create the entry,
 * capture owning references inside the callbacks, and retain typed
 * implementation objects through the type-erased shared_ptr pin
 * (created with std::make_shared at the call site, so the deleter is
 * type-correct; comphelper never dereferences it).
 *
 * Contracts:
 *  - fIsAlive() reports whether the witnessed object is still alive
 *    *and* a member of the live document (node not destroyed / page
 *    still in the live enumeration). It may only be invoked while the
 *    binding model weak reference resolves alive, under SolarMutex.
 *  - fIsSameObject(xCandidate) reports whether the candidate UNO
 *    object (freshly enumerated heading wrapper / current page) is
 *    the identical witnessed object. Same invocation rules.
 *  - Callbacks own everything they capture (strong UNO references);
 *    they must not capture unowned document/shell/page pointers.
 *    Captured references are released when the entry (or callback)
 *    is destroyed, which only happens inside registry operations.
 */
struct ActivationEntry
{
    cpo::uno::WeakReferenceHelper xModel;
    cpo::uno::WeakReferenceHelper xController;
    css::uno::Reference<css::uno::XInterface> xWitness;
    std::shared_ptr<void> xPin;
    std::function<bool(css::uno::Reference<css::uno::XInterface> const&)> fIsSameObject;
    std::function<bool()> fIsAlive;
    std::chrono::steady_clock::time_point aExpires{};
};

/** Document/controller-bound single-latest activation store plus
 * single-use target-token store implementing Phase 1b.1 identity
 * transfer from Navigator activation to outline-anchor creation.
 *
 * Lock discipline: EVERY operation requires the SolarMutex held by
 * the caller (asserted in debug builds when a SolarMutex exists).
 * Entries are created, moved, replaced, erased and destroyed only
 * inside operations, so final release of retained UNO references
 * always happens under that lock. std::shared_ptr RAII alone is not
 * relied upon for thread-safe UNO destruction.
 *
 * Identity protocol: model/controller binding uses UNO weak
 * references. A query matches a stored entry only when both weak
 * references resolve to non-null and the resolved underlying UNO
 * identities are equal. Two unresolved (null) results never match.
 *
 * Lifetimes: activation entries expire after nActivationTtlSeconds,
 * tokens after nTokenTtlSeconds; expiry is an eligibility deadline
 * enforced (and expired entries purged) on every operation, not a
 * real-time destruction guarantee. Tokens are single-use: taking a
 * token always consumes it, on success and on failure.
 *
 * Bounds: at most nMaxActivations/nMaxTokens entries. On overflow,
 * expired/dead entries are purged first; if capacity is still
 * unavailable the new entry is refused. Live entries are never
 * silently evicted.
 *
 * The singleton storage is intentionally leaked (never destroyed):
 * entry destruction at process teardown could run without the
 * SolarMutex or after document impls are gone. Entry *ownership*
 * remains ordinary RAII inside the store.
 */
class COMPHELPER_DLLPUBLIC ActivationRegistry
{
public:
    static constexpr sal_uInt32 nMaxActivations = 64;
    static constexpr sal_uInt32 nMaxTokens = 64;
    static constexpr sal_Int32 nActivationTtlSeconds = 300;
    static constexpr sal_Int32 nTokenTtlSeconds = 30;

    static ActivationRegistry& GetInstance();

    /** Record (or atomically replace) the latest activation for the
     * (model, controller) pair. Returns false when at capacity.
     */
    bool RecordActivation(css::uno::Reference<css::uno::XInterface> const& xModel,
                          css::uno::Reference<css::uno::XInterface> const& xController,
                          ActivationEntry&& rEntry);

    /** Move the activation for the pair into rOut (mint transfer).
     * The stored entry is erased in all cases. Returns false when no
     * live, unexpired activation exists for the pair.
     */
    bool TakeActivation(css::uno::Reference<css::uno::XInterface> const& xModel,
                        css::uno::Reference<css::uno::XInterface> const& xController,
                        ActivationEntry& rOut);

    /** Drop any activation for the pair (superseded/ambiguous). */
    void ClearActivation(css::uno::Reference<css::uno::XInterface> const& xModel,
                         css::uno::Reference<css::uno::XInterface> const& xController);

    /** Store a single-use token. Returns false when at capacity or
     * the id is already in use.
     */
    bool StoreToken(OUString const& sTokenId, ActivationEntry&& rEntry);

    /** Consume a token: the stored entry is erased whether or not it
     * is returned. Returns false for missing/expired tokens.
     */
    bool TakeToken(OUString const& sTokenId, ActivationEntry& rOut);

    /** Purge expired entries and entries whose model/controller
     * weak references no longer resolve.
     */
    void PurgeExpired();

    /** Test-only clock override: replaces steady_clock::now() for
     * expiry stamping/checking so tests can advance time
     * deterministically. Passing an empty function restores the
     * real clock. Production code never calls this.
     */
    static void SetClockForTest(
        std::function<std::chrono::steady_clock::time_point()> fClock);

    ActivationRegistry();
    ~ActivationRegistry();

    ActivationRegistry(ActivationRegistry const&) = delete;
    ActivationRegistry& operator=(ActivationRegistry const&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace comphelper
