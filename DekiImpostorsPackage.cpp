// Package entry point for deki-impostors.
#include "DekiImpostorsAPI.h"
#include <deki/interop/Plugin.h>

extern void DekiImpostorsRegisterComponents();
extern int DekiImpostorsGetAutoComponentCount();
extern const Deki::ComponentMeta* DekiImpostorsGetAutoComponentMeta(int index);

#ifdef DEKI_EDITOR

static bool s_ImpostorsRegistered = false;

extern "C"
{
    DEKI_IMPOSTORS_API int DekiImpostorsEnsureRegistered()
    {
        if (s_ImpostorsRegistered)
        {
            return ::DekiImpostorsGetAutoComponentCount();
        }
        s_ImpostorsRegistered = true;
        ::DekiImpostorsRegisterComponents();
        return ::DekiImpostorsGetAutoComponentCount();
    }

    DEKI_PLUGIN_API const char* DekiPluginGetName()
    {
        return "Deki Impostors Package";
    }
    DEKI_PLUGIN_API const char* DekiPluginGetVersion()
    {
#ifdef DEKI_PACKAGE_VERSION
        return DEKI_PACKAGE_VERSION;
#else
        return "0.0.0-dev";
#endif
    }
    DEKI_PLUGIN_API int DekiPluginInit()
    {
        return 0;
    }
    DEKI_PLUGIN_API void DekiPluginShutdown()
    {
        s_ImpostorsRegistered = false;
    }
    DEKI_PLUGIN_API int DekiPluginGetComponentCount()
    {
        return ::DekiImpostorsGetAutoComponentCount();
    }
    DEKI_PLUGIN_API const Deki::ComponentMeta* DekiPluginGetComponentMeta(int index)
    {
        return ::DekiImpostorsGetAutoComponentMeta(index);
    }
    DEKI_PLUGIN_API void DekiPluginRegisterComponents()
    {
        DekiImpostorsEnsureRegistered();
    }
}  // extern "C"

#endif  // DEKI_EDITOR
