/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4; fill-column: 100 -*- */
/*
 * This file is part of the Collabora Office project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */
#pragma once

#include <svx/sdrundomanager.hxx>

class SfxViewShell;
class ScSimpleUndo;
class ScDocShell;

class SC_DLLPUBLIC ScUndoManager : public SdrUndoManager
{
public:
    ~ScUndoManager();

    // Phase 2A.2 research (isolated fork only): undo/redo are blocked while
    // a document-scoped exclusive write window is active.
    void SetGuardDocShell(ScDocShell* pDocShell) { mpGuardDocShell = pDocShell; }
    virtual bool Undo() override;
    virtual bool Redo() override;

    /**
     * Checks if the topmost undo action owned by pView is independent from the topmost action undo
     * action. Sets rOffset to the offset of that independent undo action on success.
     */
    bool IsViewUndoActionIndependent(const SfxViewShell* pView, sal_uInt16& rOffset) const;

    // Phase 2A.2 research: guarding forms hiding SfxUndoManager's protected
    // non-virtual context entry points (ScTabViewShell::ExecuteUndo calls
    // these on an ScUndoManager*; .uno:Undo dispatch bypasses Undo()).
    bool UndoWithContext(SfxUndoContext& rContext);
    bool RedoWithContext(SfxUndoContext& rContext);
    using SdrUndoManager::UndoMark;

private:
    ScDocShell* mpGuardDocShell = nullptr; // Phase 2A.2 research fork guard
    static std::optional<ScRange> getAffectedRangeFromUndo(const SfxUndoAction*);
    static const ScSimpleUndo* getScSimpleUndo(const SfxUndoAction*);
};

class ScUndoRedoContext final : public SfxUndoContext
{
public:
    void SetUndoOffset(size_t nUndoOffset) { m_nUndoOffset = nUndoOffset; }

    size_t GetUndoOffset() override { return m_nUndoOffset; }

private:
    size_t m_nUndoOffset = 0;
};

/* vim:set shiftwidth=4 softtabstop=4 expandtab cinoptions=b1,g0,N-s cinkeys+=0=break: */
