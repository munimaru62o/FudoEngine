// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoLog.h"
#include "Modules/ModuleManager.h"

#include "fudo/core/base/Assert.h"

DEFINE_LOG_CATEGORY(LogFudo);

namespace
{
/** Reports a failed FUDO_ASSERT to UE's log as a fatal error, which stops the program like check(). */
void HandleFudoAssert(const fudo::core::AssertInfo& info)
{
    UE_LOG(LogFudo,
        Fatal,
        TEXT("FUDO_ASSERT failed: %s%s%s (%s:%d)"),
        UTF8_TO_TCHAR(info.Expression),
        info.Message != nullptr ? TEXT(" : ") : TEXT(""),
        info.Message != nullptr ? UTF8_TO_TCHAR(info.Message) : TEXT(""),
        UTF8_TO_TCHAR(info.File),
        info.Line);
}
} // namespace

/**
 * @class FFudoRuntimeModule
 * @brief The FudoRuntime module: connects the core's asserts to UE while it is loaded.
 */
class FFudoRuntimeModule : public IModuleInterface
{
  public:
    virtual void StartupModule() override { PreviousAssertHandler = fudo::core::SetAssertHandler(&HandleFudoAssert); }

    virtual void ShutdownModule() override
    {
        // Restore only while this module's handler is still installed,
        // so a handler that someone else installed later is not replaced
        if (fudo::core::GetAssertHandler() == &HandleFudoAssert)
        {
            fudo::core::SetAssertHandler(PreviousAssertHandler);
        }
    }

  private:
    /** The handler before StartupModule, restored by ShutdownModule if this module's handler is still installed. */
    fudo::core::AssertHandler PreviousAssertHandler = nullptr;
};

IMPLEMENT_MODULE(FFudoRuntimeModule, FudoRuntime);
