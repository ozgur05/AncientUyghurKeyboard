#include "KeyboardLayoutManager.hpp"

namespace core {

void KeyboardLayoutManager::clearActive()
{
    if (!m_current) return;
    m_current.reset();
    m_currentId.clear();
    m_currentPath.clear();
    m_currentStamp.reset();
    if (m_onChange) m_onChange(nullptr);
}

bool KeyboardLayoutManager::activate(const std::string& id)
{
    LayoutRegistry::LoadOutcome out = m_registry.load(id);
    m_lastErrors   = out.errors;
    m_lastWarnings = out.warnings;
    if (!out.ok())
        return false;

    m_current   = std::make_unique<KeyboardLayout>(std::move(*out.layout));
    m_currentId = id;
    m_currentPath = m_registry.find(id)->path;
    m_currentStamp = m_registry.stamp(m_currentPath);
    if (m_onChange)
        m_onChange(m_current.get());
    return true;
}

bool KeyboardLayoutManager::initialize(const std::string& directory,
                                       const std::string& preferredId,
                                       std::string* err)
{
    if (err) err->clear();
    m_lastErrors.clear();
    m_lastWarnings.clear();
    m_registry.scan(directory);

    if (m_registry.layouts().empty()) {
        clearActive();
        if (err) *err = "no layout files found in " + directory;
        return false;
    }

    // Prefer the requested id when it is present and valid.
    if (const LayoutInfo* pref = m_registry.find(preferredId); pref && pref->valid) {
        if (activate(preferredId))
            return true;
    }

    // Otherwise activate the first valid layout.
    for (const auto& info : m_registry.layouts()) {
        if (info.valid && activate(info.id))
            return true;
    }

    clearActive();
    if (err) *err = "no valid layout could be activated";
    return false;
}

size_t KeyboardLayoutManager::rescan(const std::string& directory)
{
    return m_registry.scan(directory);
}

bool KeyboardLayoutManager::switchTo(const std::string& id)
{
    return activate(id);
}

KeyboardLayoutManager::Refresh KeyboardLayoutManager::refresh(
    const std::string& directory, const std::string& preferredId)
{
    const bool changed = m_registry.refresh(directory);
    const auto* preferred = m_registry.find(preferredId);
    if (preferred && preferred->valid && preferredId != m_currentId)
        return activate(preferredId) ? Refresh::Activated : Refresh::Failed;
    if (!changed) return Refresh::Unchanged;

    // Track the actual file through metadata edits. A broken JSON document
    // temporarily loses its meta.id, but it hasn't been deleted.
    for (const auto& info : available()) {
        if (info.path != m_currentPath) continue;
        if (info.id == m_currentId && m_registry.stamp(info.path) == m_currentStamp)
            return Refresh::Unchanged;
        if (activate(info.id)) return Refresh::Activated;
        // On a coarse file clock, a repair can have the same stamp and size
        // as the *old* successful load. Never skip it after an invalid edit.
        m_currentStamp.reset();
        return Refresh::Failed;
    }

    // Startup without a usable layout, or the active file was renamed/removed.
    if (preferred && preferred->valid && activate(preferredId)) return Refresh::Activated;
    for (const auto& info : available())
        if (info.valid && activate(info.id)) return Refresh::Activated;

    if (!m_current) return Refresh::Unchanged;
    clearActive();
    return Refresh::Cleared;
}

bool KeyboardLayoutManager::reloadCurrent()
{
    if (m_currentId.empty())
        return false;
    return activate(m_currentId);
}

} // namespace core
